// aegl: the Core ML network behind the depth engine's neural backend (aegl/depth_coreml.h). macOS only.
// Compiled with ARC; ObjC objects that live in the C++ engine struct are held as retained void* (CFBridgingRetain).
//
// No writable globals (tools/run_thread_safety.sh scans every plug-in binary for them), no Objective-C classes of our
// own (their runtime symbols would trip the same scan): the one engine per process is a heap object that hangs off
// [NSProcessInfo processInfo] as an associated object under a selector-interned key, so every Meridian plug-in in the
// process finds the same one whatever image it was linked into. Keyed by a layout version: a plug-in built with another
// layout of Engine uses its own key and never reads this one.
#include "aegl/depth_coreml.h"

#import <CoreML/CoreML.h>
#include <CommonCrypto/CommonDigest.h>
#import <CoreVideo/CoreVideo.h>
#import <Foundation/Foundation.h>

#include <dlfcn.h>
#include <objc/runtime.h>
#include <sys/stat.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace aegl {
namespace {

constexpr const char* kModelDir = "DepthAnythingV2SmallF16.mlmodelc";
constexpr const char* kEngineKey = "io.github.awpri.meridian.depthai.engine.layout1";  // bump when Engine changes
constexpr int kCacheCap = 32;                                                 // remembered predictions (~0.4 MB each)
constexpr double kRetryMissingS = 2.0, kRetryFailedS = 15.0;                    // how long before a missing / failed model is looked for again

float HalfToFloat(std::uint16_t h) {
    const std::uint32_t sign = (std::uint32_t)(h & 0x8000u) << 16;
    std::uint32_t e = (h >> 10) & 0x1Fu, m = h & 0x3FFu;
    std::uint32_t bits;
    if (e == 0) {
        if (m == 0) {
            bits = sign;
        } else {  // subnormal half -> normal float
            e = 127 - 15 + 1;
            while (!(m & 0x400u)) {
                m <<= 1;
                --e;
            }
            m &= 0x3FFu;
            bits = sign | (e << 23) | (m << 13);
        }
    } else if (e == 31) {
        bits = sign | 0x7F800000u | (m << 13);  // inf / nan
    } else {
        bits = sign | ((e + 127 - 15) << 23) | (m << 13);
    }
    float f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

// A 128-bit content hash (two multiply-rotate chains over 8-byte words): the key of a remembered prediction.
void Hash128(const std::uint8_t* p, std::size_t n, std::uint64_t* h1, std::uint64_t* h2) {
    std::uint64_t a = 0x9E3779B97F4A7C15ull, b = 0xC2B2AE3D27D4EB4Full;
    std::size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        std::uint64_t w;
        std::memcpy(&w, p + i, 8);
        a = (a ^ w) * 0xFF51AFD7ED558CCDull;
        a = (a << 31) | (a >> 33);
        b = (b + w) * 0xC4CEB9FE1A85EC53ull;
        b ^= b >> 29;
    }
    std::uint64_t tail = 0;
    if (i < n) std::memcpy(&tail, p + i, n - i);
    a = (a ^ tail ^ (std::uint64_t)n) * 0xFF51AFD7ED558CCDull;
    b = (b + tail) * 0xC4CEB9FE1A85EC53ull;
    a ^= a >> 33;
    b ^= b >> 31;
    *h1 = a;
    *h2 = b;
}

bool IsDir(const std::string& p) {
    struct stat st;
    return !p.empty() && ::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

// The folder that holds the .plugin this code was linked into ("" when it is not in a bundle).
std::string PluginFolder() {
    Dl_info info;
    if (!dladdr(reinterpret_cast<const void*>(&PluginFolder), &info) || !info.dli_fname) return std::string();
    const std::string img = info.dli_fname;
    const std::size_t at = img.rfind(".plugin/");
    if (at == std::string::npos) return std::string();
    const std::size_t slash = img.rfind('/', at);
    return slash == std::string::npos ? std::string() : img.substr(0, slash);
}

// The model folders in search order; `found` = the first that exists.
std::vector<std::string> ModelCandidates() {
    std::vector<std::string> c;
    if (const char* env = std::getenv("MRD_DEPTH_MODEL_DIR")) {
        if (env[0]) {
            std::string e = env;
            const std::string suffix = ".mlmodelc";
            if (e.size() > suffix.size() && e.compare(e.size() - suffix.size(), suffix.size(), suffix) == 0)
                c.push_back(e);
            else
                c.push_back(e + "/" + kModelDir);
            return c;  // an explicit folder is the only place
        }
    }
    const std::string pf = PluginFolder();
    if (!pf.empty()) c.push_back(pf + "/Models/" + kModelDir);
    if (const char* home = std::getenv("HOME")) {
        if (home[0]) c.push_back(std::string(home) + "/Library/Application Support/Meridian/Models/" + kModelDir);
    }
    return c;
}

std::string FindModel() {
    for (const std::string& p : ModelCandidates())
        if (IsDir(p)) return p;
    return std::string();
}

double NowS() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

enum EngineState : int { kUntried = 0, kLoaded = 1, kMissing = 2, kFailed = 3 };

struct Entry {
    std::uint64_t h1 = 0, h2 = 0, stamp = 0;
    std::vector<std::uint16_t> half;
};

// One Core ML model with its input buffer, its lock and its memory of predictions.
struct Engine {
    std::mutex state_mu;  // the fields below that are not marked pred_mu: held only briefly
    std::mutex pred_mu;   // loading and predicting (one at a time; the model and the pixel buffer belong to it)
    int state = kUntried;
    std::string fixed_path;  // set: this engine's model (a private engine); empty: search the folders
    std::string path, detail;
    double last_try = -1e9;
    std::vector<Entry> cache;  // state_mu
    std::uint64_t tick = 0;    // state_mu
    unsigned long long predictions = 0, cache_hits = 0;  // state_mu
    double last_ms = 0.0, load_ms = 0.0;                 // state_mu
    // pred_mu:
    void* model = nullptr;    // retained MLModel
    void* pixbuf = nullptr;   // retained CVPixelBuffer, kNetW x kNetH BGRA
    std::string in_name, out_name;

    ~Engine() {  // a private engine (tests); the process-wide one is never destroyed
        if (model) CFBridgingRelease(model);
        if (pixbuf) CFRelease((CVPixelBufferRef)pixbuf);
    }
};

void LogOnce(const std::string& line) { NSLog(@"Meridian depth AI: %s", line.c_str()); }

// The model folder is checked against the manifest the build (cmake/DepthModel.cmake) or tools/fetch_depth_model.sh
// wrote into it, BEFORE Core ML sees it: a missing, empty, truncated or altered model.mil makes +[MLModel
// modelWithContentsOfURL:] dereference null inside Core ML (review of feat/depth-ai: SIGSEGV on the render thread, which
// takes After Effects down), so a folder that does not match is refused like a missing model. The manifest is
// `shasum -a 256` output ("<64 hex>  ./<path>" per file); it must list the files Core ML reads. ~30 ms for the 49 MB of
// weights, once per load attempt.
constexpr const char* kManifest = "MeridianModel.sha256";

bool Sha256File(const std::string& path, std::string* hex) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    CC_SHA256_CTX ctx;
    CC_SHA256_Init(&ctx);
    std::vector<unsigned char> buf(1 << 20);
    std::size_t n = 0;
    while ((n = std::fread(buf.data(), 1, buf.size(), f)) > 0) CC_SHA256_Update(&ctx, buf.data(), (CC_LONG)n);
    const bool ok = !std::ferror(f);
    std::fclose(f);
    if (!ok) return false;
    unsigned char md[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256_Final(md, &ctx);
    static constexpr char kDigits[] = "0123456789abcdef";  // a const array (__TEXT), not a writable static pointer
    hex->clear();
    for (unsigned char c : md) {
        hex->push_back(kDigits[c >> 4]);
        hex->push_back(kDigits[c & 15]);
    }
    return true;
}

// True when every file the manifest lists has its hash and the files Core ML needs are listed; else *why says what.
bool VerifyModel(const std::string& dir, std::string* why) {
    FILE* f = std::fopen((dir + "/" + kManifest).c_str(), "r");
    if (!f) {
        *why = std::string("no ") + kManifest + " in " + dir + " (reinstall the model: tools/fetch_depth_model.sh)";
        return false;
    }
    char line[1024];
    int listed = 0;
    bool mil = false, data = false, weights = false;
    while (std::fgets(line, sizeof(line), f)) {
        std::string l = line;
        while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
        if (l.empty()) continue;
        if (l.size() < 67 || l[64] != ' ' || l[65] != ' ') {
            std::fclose(f);
            *why = std::string("malformed ") + kManifest;
            return false;
        }
        std::string rel = l.substr(66);
        if (rel.compare(0, 2, "./") == 0) rel = rel.substr(2);
        if (rel.empty() || rel.find("..") != std::string::npos || rel[0] == '/') {
            std::fclose(f);
            *why = std::string("bad path in ") + kManifest;
            return false;
        }
        std::string got;
        if (!Sha256File(dir + "/" + rel, &got) || got != l.substr(0, 64)) {
            std::fclose(f);
            *why = "model file missing or damaged: " + rel;
            return false;
        }
        ++listed;
        mil = mil || rel == "model.mil";
        data = data || rel == "coremldata.bin";
        weights = weights || rel == "weights/weight.bin";
    }
    std::fclose(f);
    if (!listed || !mil || !data || !weights) {
        *why = std::string(kManifest) + " does not cover model.mil, coremldata.bin and weights/weight.bin";
        return false;
    }
    return true;
}

bool LoadLocked(Engine* e) {  // pred_mu held
    @autoreleasepool {
        const double t0 = NowS();
        const std::string path = e->fixed_path.empty() ? FindModel() : (IsDir(e->fixed_path) ? e->fixed_path : std::string());
        {
            std::lock_guard<std::mutex> lk(e->state_mu);
            e->last_try = t0;
            if (path.empty()) {
                e->state = kMissing;
                std::string tried;
                for (const std::string& c : ModelCandidates()) tried += (tried.empty() ? "" : "; ") + c;
                e->detail = e->fixed_path.empty() ? "model not found in: " + (tried.empty() ? std::string("(no folder)") : tried)
                                                  : "model not found: " + e->fixed_path;
            }
        }
        if (path.empty()) {
            LogOnce(e->detail);
            return false;
        }
        {
            std::string why;
            if (!VerifyModel(path, &why)) {
                {
                    std::lock_guard<std::mutex> lk(e->state_mu);
                    e->state = kFailed;
                    e->detail = why;
                }
                LogOnce(why);
                return false;
            }
        }
        NSError* err = nil;
        MLModelConfiguration* cfg = [[MLModelConfiguration alloc] init];
        cfg.computeUnits = MLComputeUnitsAll;
        MLModel* m = [MLModel modelWithContentsOfURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]
                                                                   isDirectory:YES]
                                       configuration:cfg
                                               error:&err];
        std::string in_name, out_name;
        if (m) {
            for (NSString* k in m.modelDescription.inputDescriptionsByName)
                if (m.modelDescription.inputDescriptionsByName[k].type == MLFeatureTypeImage) {
                    in_name = k.UTF8String;
                    break;
                }
            for (NSString* k in m.modelDescription.outputDescriptionsByName)
                if (m.modelDescription.outputDescriptionsByName[k].type == MLFeatureTypeImage) {
                    out_name = k.UTF8String;
                    break;
                }
        }
        CVPixelBufferRef pb = nullptr;
        if (m && !in_name.empty() && !out_name.empty()) {
            NSDictionary* attrs = @{(id)kCVPixelBufferIOSurfacePropertiesKey : @{}};
            if (CVPixelBufferCreate(kCFAllocatorDefault, mrd::kNetW, mrd::kNetH, kCVPixelFormatType_32BGRA,
                                    (__bridge CFDictionaryRef)attrs, &pb) != kCVReturnSuccess)
                pb = nullptr;
        }
        std::lock_guard<std::mutex> lk(e->state_mu);
        if (!m || in_name.empty() || out_name.empty() || !pb) {
            e->state = kFailed;
            e->detail = !m ? std::string("model load failed: ") + (err ? err.localizedDescription.UTF8String : "unknown error")
                           : "model has no image input / output";
            if (pb) CFRelease(pb);
            LogOnce(e->detail);
            return false;
        }
        e->model = (void*)CFBridgingRetain(m);
        e->pixbuf = (void*)pb;  // the create reference
        e->in_name = in_name;
        e->out_name = out_name;
        e->path = path;
        e->state = kLoaded;
        e->detail.clear();
        e->load_ms = (NowS() - t0) * 1000.0;
        return true;
    }
}

// True when predictions can run; loads (once) if needed.
bool EnsureReady(Engine* e) {
    {
        std::lock_guard<std::mutex> lk(e->state_mu);
        if (e->state == kLoaded) return true;
        const double wait = e->state == kMissing ? kRetryMissingS : (e->state == kFailed ? kRetryFailedS : 0.0);
        if (e->state != kUntried && NowS() - e->last_try < wait) return false;
    }
    std::lock_guard<std::mutex> pl(e->pred_mu);  // one thread loads; the rest wait here, then see the result
    {
        std::lock_guard<std::mutex> lk(e->state_mu);
        if (e->state == kLoaded) return true;
        const double wait = e->state == kMissing ? kRetryMissingS : (e->state == kFailed ? kRetryFailedS : 0.0);
        if (e->state != kUntried && NowS() - e->last_try < wait) return false;
    }
    return LoadLocked(e);
}

bool PredictOn(Engine* e, const std::uint8_t* bgra, float* out) {
    if (!EnsureReady(e)) return false;
    const std::size_t npx = (std::size_t)mrd::kNetW * mrd::kNetH;
    std::uint64_t h1, h2;
    Hash128(bgra, npx * 4, &h1, &h2);
    auto from_cache = [&]() {  // state_mu NOT held
        std::lock_guard<std::mutex> lk(e->state_mu);
        for (Entry& c : e->cache)
            if (c.h1 == h1 && c.h2 == h2 && c.half.size() == npx) {
                c.stamp = ++e->tick;
                ++e->cache_hits;
                for (std::size_t i = 0; i < npx; ++i) out[i] = HalfToFloat(c.half[i]);
                return true;
            }
        return false;
    };
    if (from_cache()) return true;
    std::lock_guard<std::mutex> pl(e->pred_mu);
    if (from_cache()) return true;  // another thread predicted it while this one waited
    @autoreleasepool {
        CVPixelBufferRef pb = (CVPixelBufferRef)e->pixbuf;
        if (CVPixelBufferLockBaseAddress(pb, 0) != kCVReturnSuccess) return false;
        std::uint8_t* dst = (std::uint8_t*)CVPixelBufferGetBaseAddress(pb);
        const std::size_t rb = CVPixelBufferGetBytesPerRow(pb);
        for (int y = 0; y < mrd::kNetH; ++y) std::memcpy(dst + (std::size_t)y * rb, bgra + (std::size_t)y * mrd::kNetW * 4, (std::size_t)mrd::kNetW * 4);
        CVPixelBufferUnlockBaseAddress(pb, 0);

        const double t0 = NowS();
        NSError* err = nil;
        MLModel* m = (__bridge MLModel*)e->model;
        MLDictionaryFeatureProvider* in = [[MLDictionaryFeatureProvider alloc]
            initWithDictionary:@{[NSString stringWithUTF8String:e->in_name.c_str()] : [MLFeatureValue featureValueWithPixelBuffer:pb]}
                         error:&err];
        if (!in) return false;
        id<MLFeatureProvider> res = [m predictionFromFeatures:in error:&err];
        if (!res) {
            std::lock_guard<std::mutex> lk(e->state_mu);
            e->detail = std::string("prediction failed: ") + (err ? err.localizedDescription.UTF8String : "unknown error");
            return false;
        }
        CVPixelBufferRef ob = [res featureValueForName:[NSString stringWithUTF8String:e->out_name.c_str()]].imageBufferValue;
        if (!ob || (int)CVPixelBufferGetWidth(ob) != mrd::kNetW || (int)CVPixelBufferGetHeight(ob) != mrd::kNetH) return false;
        const OSType fmt = CVPixelBufferGetPixelFormatType(ob);
        if (fmt != kCVPixelFormatType_OneComponent16Half && fmt != kCVPixelFormatType_OneComponent32Float) return false;
        if (CVPixelBufferLockBaseAddress(ob, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) return false;
        const std::uint8_t* src = (const std::uint8_t*)CVPixelBufferGetBaseAddress(ob);
        const std::size_t orb = CVPixelBufferGetBytesPerRow(ob);
        Entry fresh;
        fresh.h1 = h1;
        fresh.h2 = h2;
        fresh.half.resize(npx);
        for (int y = 0; y < mrd::kNetH; ++y) {
            const std::uint8_t* row = src + (std::size_t)y * orb;
            for (int x = 0; x < mrd::kNetW; ++x) {
                const std::size_t i = (std::size_t)y * mrd::kNetW + x;
                if (fmt == kCVPixelFormatType_OneComponent16Half) {
                    std::uint16_t h;
                    std::memcpy(&h, row + (std::size_t)x * 2, 2);
                    fresh.half[i] = h;
                    out[i] = HalfToFloat(h);
                } else {
                    float f;
                    std::memcpy(&f, row + (std::size_t)x * 4, 4);
                    out[i] = f;
                    // keep as a half in the cache (outputs are normalized to 0..1: half precision is exact enough)
                    std::uint32_t b;
                    std::memcpy(&b, &f, 4);
                    const std::uint32_t sign = (b >> 16) & 0x8000u;
                    const int ex = (int)((b >> 23) & 0xFF) - 127 + 15;
                    std::uint16_t h = ex <= 0 ? (std::uint16_t)sign : (ex >= 31 ? (std::uint16_t)(sign | 0x7BFFu) : (std::uint16_t)(sign | ((std::uint32_t)ex << 10) | ((b >> 13) & 0x3FFu)));
                    fresh.half[i] = h;
                }
            }
        }
        CVPixelBufferUnlockBaseAddress(ob, kCVPixelBufferLock_ReadOnly);
        const double ms = (NowS() - t0) * 1000.0;
        std::lock_guard<std::mutex> lk(e->state_mu);
        ++e->predictions;
        e->last_ms = ms;
        fresh.stamp = ++e->tick;
        if ((int)e->cache.size() < kCacheCap) {
            e->cache.push_back(std::move(fresh));
        } else {
            std::size_t oldest = 0;
            for (std::size_t i = 1; i < e->cache.size(); ++i)
                if (e->cache[i].stamp < e->cache[oldest].stamp) oldest = i;
            e->cache[oldest] = std::move(fresh);
        }
        return true;
    }
}

// The process-wide engine.
Engine* SharedEngine() {
    id host = [NSProcessInfo processInfo];
    const void* key = (const void*)sel_registerName(kEngineKey);
    @synchronized(host) {
        NSValue* v = objc_getAssociatedObject(host, key);
        if (!v) {
            v = [NSValue valueWithPointer:new Engine()];
            objc_setAssociatedObject(host, key, v, OBJC_ASSOCIATION_RETAIN);
        }
        return (Engine*)v.pointerValue;
    }
}

const char* StateText(int s) {
    switch (s) {
        case kMissing: return "Depth AI model not found";
        case kFailed: return "Depth AI model failed to load";
        default: return "";
    }
}

// An engine of its own (tests): owns a private Engine, never shared.
class PrivateNet final : public mrd::DepthNet {
public:
    explicit PrivateNet(const char* path) { e_.fixed_path = path ? path : ""; }
    const char* Name() const override { return "Core ML (private)"; }
    bool Ready() const override { return EnsureReady(&e_); }
    const char* Status() const override {
        std::lock_guard<std::mutex> lk(e_.state_mu);
        return StateText(e_.state);
    }
    bool Predict(const std::uint8_t* bgra, float* out) const override { return PredictOn(&e_, bgra, out); }
    Engine* engine() const { return &e_; }

private:
    mutable Engine e_;
};

}  // namespace

const char* SharedDepthNet::Name() const { return "Core ML Depth Anything V2 Small"; }
bool SharedDepthNet::Ready() const { return EnsureReady(SharedEngine()); }
const char* SharedDepthNet::Status() const {
    Engine* e = SharedEngine();
    std::lock_guard<std::mutex> lk(e->state_mu);
    return StateText(e->state);
}
bool SharedDepthNet::Predict(const std::uint8_t* bgra, float* out) const { return PredictOn(SharedEngine(), bgra, out); }

DepthAiState DepthAiStateNow() {
    Engine* e = SharedEngine();
    {
        std::lock_guard<std::mutex> lk(e->state_mu);
        if (e->state == kLoaded) return kDepthAiReady;
        if (e->state == kFailed) return kDepthAiFailed;
    }
    return FindModel().empty() ? kDepthAiNotFound : kDepthAiFound;
}

int DepthAiEnsureInt() {
    SharedDepthNet net;
    (void)net.Ready();  // loads on the first call (a failure is retried after a pause)
    return (int)DepthAiStateNow();
}

const char* DepthAiStatusLine(DepthAiState s) {
    switch (s) {
        case kDepthAiUnavailable: return "Depth AI is not available on this platform";
        case kDepthAiNotFound: return "Depth AI model not found";
        case kDepthAiFailed: return "Depth AI model failed to load";
        default: return "";
    }
}

std::string DepthAiDescribe() {
    Engine* e = SharedEngine();
    std::string s;
    {
        std::lock_guard<std::mutex> lk(e->state_mu);
        const char* names[] = {"not tried", "loaded", "model missing", "load failed"};
        s += std::string("state: ") + names[e->state] + "\n";
        if (!e->path.empty()) s += "model: " + e->path + "\n";
        if (!e->detail.empty()) s += "detail: " + e->detail + "\n";
        s += "predictions: " + std::to_string(e->predictions) + ", cache hits: " + std::to_string(e->cache_hits) + "\n";
    }
    s += "searched:";
    for (const std::string& c : ModelCandidates()) s += "\n  " + c;
    return s;
}

std::unique_ptr<mrd::DepthNet> MakeCoreMlDepthNet(const char* mlmodelc_path) { return std::make_unique<PrivateNet>(mlmodelc_path); }

DepthAiStats DepthAiStatsOf(const mrd::DepthNet* net) {
    Engine* e = SharedEngine();
    if (net) {
        if (const PrivateNet* p = dynamic_cast<const PrivateNet*>(net)) e = p->engine();
    }
    DepthAiStats st;
    std::lock_guard<std::mutex> lk(e->state_mu);
    st.predictions = e->predictions;
    st.cache_hits = e->cache_hits;
    st.last_ms = e->last_ms;
    st.load_ms = e->load_ms;
    return st;
}

}  // namespace aegl
