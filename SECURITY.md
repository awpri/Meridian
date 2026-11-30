# Security policy

## Reporting a vulnerability

Do not include exploit details in a public issue. Report vulnerabilities through
[GitHub's private reporting form](https://github.com/awpri/Meridian/security/advisories/new).
Include the affected commit, the effect and settings involved, reproduction steps
(a small project or frame that shows the problem), and the expected impact.
No response deadline is currently promised.

## System and scope

Meridian is a set of native plug-ins loaded into Adobe After Effects (and its render
engine). They run inside the host process with the user's privileges, read the
pixels and parameters the host hands them, and draw custom controls in the Effect
Controls panel. The plug-ins make no network connections. The optional depth
backend loads a Core ML model from a `Models` folder next to the plug-ins, or from
`~/Library/Application Support/Meridian/Models`. A model folder that does not match
its SHA-256 manifest is refused before it is loaded.

Build tooling (`tools/`, CMake scripts) runs on a developer's machine;
`tools/fetch_depth_model.sh` downloads the model from Hugging Face over HTTPS and
checks its hash.

## Required properties

- Parameter values, layer contents and project data are untrusted input. Out-of-range
  values, empty or huge layers, extreme downsampling and NaN or infinite pixels must
  not crash the host, read or write out of bounds, or hang a render.
- Saved data an effect reads back (arbitrary-data parameters such as gradient stops
  or a stabilization analysis) is validated for size and version before use.
- Plug-ins must be safe under Multi-Frame Rendering: no writable global state.
- A model or data file is used only after its integrity check passes.

## Reporting context

Assess findings by the reachable entry point and demonstrated impact. A crash or
memory error triggered by a project file or footage someone else can supply is in
scope. No vulnerability category or component is excluded by this policy. Tests and
checks describe intended behavior; they do not establish that every path is safe.
