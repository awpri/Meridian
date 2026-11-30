# Effect catalog

297 effects in 10 categories. In After Effects they are in the **Effect** menu,
under the *Meridian* categories (for example *Meridian Blur & Focus*).
Every effect renders on the CPU at 8, 16 and 32 bits per channel and on the GPU through Metal.

This page is generated from each effect's manifest (`effects/<slug>/effect.toml`) by
`tools/gen_catalog.py`; edit the manifest, not this file. The status of each effect is tracked in
[BACKLOG.md](../BACKLOG.md).

| Category | Effects |
| --- | ---: |
| [Blur & Focus](#blur--focus) | 24 |
| [Distort](#distort) | 35 |
| [Light](#light) | 41 |
| [Stylize](#stylize) | 40 |
| [Generate](#generate) | 31 |
| [Color](#color) | 13 |
| [Film](#film) | 19 |
| [Time](#time) | 17 |
| [Transitions](#transitions) | 66 |
| [Utility](#utility) | 11 |

## Blur & Focus

<a id="blur_channels"></a>

### MRD Channel Blur

Blurs each channel by its own amount (full-resolution pixels) with a Gaussian, triangle or box filter, for chromatic smears and soft color fringes; Alpha Blur softens the matte alone. Blur Rel X and Y stretch the blur horizontally or vertically (percent). Channels are blurred straight (unpremultiplied), like the classic channel blur.

`MRD_BlurChannels` · [manifest](../effects/blur_channels/effect.toml)

<a id="blur_chroma"></a>

### MRD Chroma Blur

Splits the image into luminance and chrominance (Rec.709), blurs each by its own amount (full-resolution pixels) and recombines: blur only the chroma to clean up color noise and compression blockiness while keeping detail sharp, or only the luma for a dreamy look with crisp color. Luma Scale and Chroma Scale boost or remove either component (0% chroma = black and white).

`MRD_BlurChroma` · [manifest](../effects/blur_chroma/effect.toml)

<a id="convolve"></a>

### MRD Convolve

Filters the layer with a 5x5 convolution matrix: blur, sharpen, edge-detect, emboss or any custom kernel. Preset picks a built-in kernel (Custom uses the M11..M55 matrix; M33 is the center). Normalize divides by the sum of the weights when it is not zero; Scale and Offset then adjust the result, and Absolute Value folds negative results (useful for edge kernels). Alpha either keeps the original alpha or convolves it too (premultiplied).

`MRD_Convolve` · [manifest](../effects/convolve/effect.toml)

<a id="convolve_comp"></a>

### MRD Convolve Comp

Convolves a foreground and this layer (the background) with the image of the Kernel Layer, each at its own size, then composites the foreground over the background using the foreground's alpha as the matte. A copy of the kernel's shape is stamped on every point of each layer, weighted by its brightness: a disc gives a defocus (like MRD Rack Defocus Comp), a star a glare. Foreground Size and Background Size are the kernel's width in full-resolution pixels (up to 33 render pixels; 1 leaves that layer sharp), so either or both can be blurred. Kernel From picks what in the kernel layer weights it (Invert Kernel flips it); Highlights boosts bright spots before the convolution; Brightness scales the result. Without a kernel layer the kernel is a disc. The kernel layer should be no larger than this layer.

`MRD_ConvolveComp` · [manifest](../effects/convolve_comp/effect.toml)

<a id="deband"></a>

### MRD Deband

Removes banding from gradients: each flat pixel is replaced by the average of four reference pixels scattered around it (within Diffuse Radius, full-resolution pixels) when they all lie within Diffuse Threshold, and a touch of Grain dithers the result so it stays smooth at 8 bits. Real edges are kept: first set Show to Edges and raise Edge Threshold until the banding steps disappear from the edge view, then switch back to Result. Thresholds and Grain are in 8-bit levels.

`MRD_Deband` · [manifest](../effects/deband/effect.toml)

<a id="diffuse"></a>

### MRD Diffuse

Scrambles the layer's pixels: every pixel takes the color of a random pixel within Diffuse Amount (full-resolution pixels) of it, a grainy frosted-glass blur that keeps its edges' positions but not their sharpness. Blur Rel X and Blur Rel Y stretch the area horizontally or vertically (0 on one axis scatters only along the other). Shape picks a square or a round area. The scramble is tied to the full-resolution pixel grid, so previews match the final render's look; Animate re-scrambles every frame for a boiling texture, and Seed picks another scramble. Repeat Edge Pixels fills what a scatter pulls from outside the layer with the edge pixels.

`MRD_Diffuse` · [manifest](../effects/diffuse/effect.toml)

<a id="blur_directional"></a>

### MRD Directional Blur

Blurs along one direction with a Gaussian, triangle or box filter. Direction 0 blurs horizontally, 90 vertically; Blur Length is the filter width in full-resolution pixels. Red, Green, Blue and Alpha Length scale the blur per channel (percent of Blur Length) for chromatic smears. Repeat Edge Pixels keeps the frame edges solid instead of fading them.

`MRD_BlurDirectional` · [manifest](../effects/blur_directional/effect.toml)

<a id="edge_blur"></a>

### MRD Edge Blur

Finds the edges within the Matte layer and blurs the layer at those edges — softening a keyed or composited outline without touching the rest. Edges are where the matte's brightness changes (a white-on-transparent matte: its alpha); without a Matte, the layer's own edges. Edge Width widens the band around each edge (full-resolution pixels), Edge Threshold ignores faint edges and Edge Softness ramps the blur in; Edge Gain strengthens weak edges. Blur Width is the blur at full edge strength (full-resolution pixels, at most 48 render pixels). Show Edges displays the blur amount to tune the band.

`MRD_EdgeBlur` · [manifest](../effects/edge_blur/effect.toml)

<a id="edge_aware_blur"></a>

### MRD Edge-Aware Blur

Blurs regions of similar color while keeping the edges between different colors sharp (a bilateral filter): skin, skies and flat areas smooth out, outlines stay crisp. Radius is the blur reach in full-resolution pixels (at most 20 render pixels); Tolerance is how different two colors may be and still blend.

`MRD_EdgeAwareBlur` · [manifest](../effects/edge_aware_blur/effect.toml)

<a id="blur_gauss"></a>

### MRD Gauss Blur

Softens the image with a separable Gaussian, triangle, or box filter. Blur Width sets the overall softness in pixels; Direction restricts the blur to one axis. Edges: Repeat smears the border outward, fading gradually with the blur; Transparent fades and darkens at the frame; Hold Frame keeps a hard border locked to the layer bounds.

`MRD_BlurGauss` · [manifest](../effects/blur_gauss/effect.toml)

<a id="grain_removal"></a>

### MRD Grain Removal

Removes grain and noise while keeping edges: an edge-preserving (bilateral) smoothing — Smoothness in full-resolution pixels, Detail Tolerance the color difference it still averages across — blended in separately for luminance and chroma (chroma noise usually needs more), and held back wherever Edges Threshold / Edges Scale find an edge. Show Edges to tune the edge mask first.

`MRD_GrainRemoval` · [manifest](../effects/grain_removal/effect.toml)

<a id="kernel_convolve"></a>

### MRD Kernel Convolve

Convolves the layer with the image of the Kernel Layer: a copy of the kernel's shape is stamped on every point of the layer, weighted by its brightness, so bright spots take the kernel's shape (a disc gives a defocus, a star a glare). Size is the kernel's width in full-resolution pixels (up to 33 render pixels); Kernel From picks what in the kernel layer weights it (Invert Kernel flips it); Highlights boosts bright spots before the convolution; Brightness scales the result, Mix blends over the original. Without a kernel layer the kernel is a disc. The kernel layer should be no larger than this layer.

`MRD_KernelConvolve` · [manifest](../effects/kernel_convolve/effect.toml)

<a id="lens_defocus"></a>

### MRD Lens Defocus

A full lens-defocus simulator: iris-shaped bokeh (Iris Points, Roundness, Iris Rotation), gamma-domain averaging with Highlight Boost, bright bokeh rims (Rim Brightness), Chromatic Aberration that sizes the red and blue bokeh apart, and Cat's Eye — the mechanical vignetting of real lenses that squeezes bokeh into cat's-eye shapes toward the frame edges. Radius is the circle of confusion (full-resolution pixels).

`MRD_LensDefocus` · [manifest](../effects/lens_defocus/effect.toml)

<a id="median"></a>

### MRD Median

A median filter: each pixel becomes the middle value of its neighborhood, per channel. Removes isolated specks, dust and salt-and-pepper noise while keeping edges; larger radii flatten detail into a painterly look. Radius is in full-resolution pixels (at most 15 render pixels); Shape picks a square or round neighborhood. Median Alpha filters the alpha too (otherwise it is kept).

`MRD_Median` · [manifest](../effects/median/effect.toml)

<a id="blur_motion"></a>

### MRD Motion Blur

Blurs the layer through a path of transformations: from the Start scale / rotation / offset to the End ones, around Center. Zoom (End Scale above 100) gives a radial zoom burst, End Rotation a spin blur, End Offset a straight streak, and any mix combines them. Start and End describe space, not time. Samples sets the smoothness; offsets are in full-resolution pixels.

`MRD_BlurMotion` · [manifest](../effects/blur_motion/effect.toml)

<a id="prism_defocus"></a>

### MRD Prism Defocus

Defocuses each color channel into a ring of its own size, like light split by a prism: bright points become overlapping red, green and blue bokeh rings. Radius is the base circle of confusion (full-resolution pixels); Red/Green/Blue Size scale each channel's ring (percent); Ring Thickness sets how much of each disc is filled (100% = solid discs).

`MRD_PrismDefocus` · [manifest](../effects/prism_defocus/effect.toml)

<a id="defocus"></a>

### MRD Rack Defocus

Defocuses the layer like a real lens: every pixel spreads into the shape of the iris (circle of confusion) instead of a Gaussian smear, so bright spots bloom into clean bokeh shapes. Radius is the circle of confusion (full-resolution pixels, at most 63 render pixels); Iris Points gives a polygonal aperture (below 3 = round), Roundness rounds its sides and Iris Rotation turns it. Use Gamma averages in a gamma domain so highlights keep their punch; Highlight Boost brightens bokeh from pixels above Highlight Threshold.

`MRD_RackDefocus` · [manifest](../effects/defocus/effect.toml)

<a id="rack_defocus_comp"></a>

### MRD Rack Defocus Comp

Composites the Foreground layer over this layer (the background) while defocusing each by its own amount, as a lens racking focus between planes: the Foreground's alpha is its matte, and an optional Middle layer is composited between the two with its own defocus. Each defocus spreads pixels into the iris shape (Iris Points, Roundness, Iris Rotation — as MRD Rack Defocus), with Use Gamma and Highlight Threshold / Boost making bright spots bloom into bokeh. Defocus amounts are circle-of-confusion radii in full-resolution pixels (at most 63 render pixels).

`MRD_RackDefocusComp` · [manifest](../effects/rack_defocus_comp/effect.toml)

<a id="sharpen"></a>

### MRD Sharpen

Sharpens the image with an unsharp mask: the difference between the image and a Gaussian-blurred copy is scaled by Amount and added back. Radius sets the size of detail that gets enhanced; larger values emphasize broader structures. Alpha is left untouched and the layer bounds never grow.

`MRD_Sharpen` · [manifest](../effects/sharpen/effect.toml)

<a id="soft_focus"></a>

### MRD Soft Focus

A soft-focus / diffusion-filter look: a blurred copy (Blur Width, full-resolution pixels) is mixed with the original (Mix), and highlights whose brightness clears Bloom Threshold glow into their surroundings in their own color (Bloom). The blur is premultiplied, so transparent areas never darken the glow.

`MRD_SoftFocus` · [manifest](../effects/soft_focus/effect.toml)

<a id="temporal_denoise"></a>

### MRD Temporal Denoise

Removes grain and noise by averaging each pixel with the same pixel in up to Radius frames before and after — but only where those frames match the current one: a frame whose brightness at the pixel differs by much more than Tolerance counts less and less, so moving objects keep their own frame while static areas (where noise is the difference) are smoothed. Weighting favors the nearer frames (Triangle) or treats them alike (Box); Amount mixes the result over the layer. The temporal half of MRD Grain Removal (which is spatial); no motion compensation in this version.

`MRD_TemporalDenoise` · [manifest](../effects/temporal_denoise/effect.toml)

<a id="z_blur"></a>

### MRD Z Blur

Blurs the layer by different amounts according to depth, with a smooth gaussian blur. Depth Source chooses where the depth comes from: Depth Layer (only the Depth layer: with none connected there is no depth and the layer is not blurred), Layer Brightness (the Depth layer, else this layer's own brightness: the original behavior and the default), Estimated (Classic) (the depth engine's multi-cue estimate of this layer's own video, as MRD Depth Estimate at its default settings, averaged over five frames) or Estimated (AI) (a neural network, Depth Anything V2 Small through Core ML: it copes with smoke, interiors and flat scenes the Classic cues cannot; Apple silicon / macOS, needs its model file, and while the model is missing the Depth Source label says so and the Classic estimate is used instead). With an Estimated source the Depth layer is greyed out and the depth is far = white, so leave Depth Is on Black Is Near or flip it to invert the estimate. Pixels within Depth of Field of Focus Depth stay sharp; beyond it the blur grows to Max Blur (full-resolution pixels, at most 48 render pixels) over Blur Falloff. Sharp areas never bleed into blurred ones: each sample only counts if its own blur reaches the pixel. Show Blur Amount or In Focus Zone to set the focus.

`MRD_ZBlur` · [manifest](../effects/z_blur/effect.toml)

<a id="z_convolve"></a>

### MRD Z Convolve

Convolves the layer with a kernel that grows and shrinks with depth: Kernel picks its shape (disc, polygon, ring — a bright-rimmed catadioptric look — or gaussian). The catalog's ZConvolve takes the kernel from a clip; this version uses built-in shapes. Depth Source chooses where the depth comes from: Depth Layer (only the Depth layer: with none connected there is no depth and the layer is not convolved), Layer Brightness (the Depth layer, else this layer's own brightness: the original behavior and the default), Estimated (Classic) (the depth engine's multi-cue estimate of this layer's own video, as MRD Depth Estimate at its default settings, averaged over five frames) or Estimated (AI) (a neural network, Depth Anything V2 Small through Core ML: it copes with smoke, interiors and flat scenes the Classic cues cannot; Apple silicon / macOS, needs its model file, and while the model is missing the Depth Source label says so and the Classic estimate is used instead). With an Estimated source the Depth layer is greyed out and the depth is far = white, so leave Depth Is on Black Is Near or flip it to invert the estimate. Pixels within Depth of Field of Focus Depth stay sharp; beyond it the blur grows to Max Blur (full-resolution pixels, at most 48 render pixels) over Blur Falloff. Sharp areas never bleed into blurred ones: each sample only counts if its own blur reaches the pixel. Show Blur Amount or In Focus Zone to set the focus.

`MRD_ZConvolve` · [manifest](../effects/z_convolve/effect.toml)

<a id="z_defocus"></a>

### MRD Z Defocus

Defocuses the layer by depth like a real lens: out-of-focus areas spread into iris-shaped bokeh (Iris Blades, Iris Rotation; below 3 blades = round), averaged in a gamma domain (Gamma) so highlights bloom into bright discs. WHERE THE DEPTH COMES FROM is Depth Source: Estimated (Classic) works it out from this layer's own video (the MRD Depth Estimate engine at its default settings: ground plane, haze, sharpness and, when the camera moves, parallax, averaged over five frames); Estimated (AI) does it with a neural network (Depth Anything V2 Small through Core ML: it copes with smoke, interiors and flat scenes the Classic cues cannot; Apple silicon / macOS, needs its model file, and while the model is missing the Depth Source label says so and the Classic estimate is used instead); nothing else is needed for either and the Depth layer is greyed out. Depth Layer uses a depth map you supply in the Depth layer menu (a rendered Z pass, a painted gradient, or this layer duplicated with MRD Depth Estimate applied: duplicate the layer, apply MRD Depth Estimate to the copy, switch the copy's eye off, choose the copy as the Depth layer and set the second menu next to it to Effects & Masks), and defocuses nothing while none is chosen. Layer Brightness (the original behavior, the default of projects saved before Depth Source existed) is Depth Layer that falls back to this layer's own brightness when no Depth layer is chosen. Depth Is says which end of the gray scale is near (Black Is Near for a map with white = far; for Estimated leave it on Black Is Near, or flip it to invert the estimate). Pixels within Depth of Field of Focus Depth stay sharp; beyond it the blur grows to Max Blur (full-resolution pixels, at most 48 render pixels) over Blur Falloff; set the focus with Show = Blur Amount or In Focus Zone. Depth Smooth blurs the depth map (in full-resolution pixels) so the focus edges are not hard; with an Estimated source the smoothing repeats the frame's edge pixels, with a Depth layer or Layer Brightness turn on Extend Depth Edges to get the same (off, a band along the frame's border fades toward depth 0 and can come into focus). Sharp areas never bleed into blurred ones: each sample only counts if its own blur reaches the pixel.

`MRD_ZDefocus` · [manifest](../effects/z_defocus/effect.toml)


## Distort

<a id="warp_bubble"></a>

### MRD Bubble Warp

Warps the image with smooth, bubbly noise — heat haze, underwater wobble, liquid glass. Amplitude and Size are in full-resolution pixels, Detail adds finer ripples, and Shift Speed X/Y drifts the pattern automatically (pixels per second). Seed picks a different pattern.

`MRD_WarpBubble` · [manifest](../effects/warp_bubble/effect.toml)

<a id="warp_bubble2"></a>

### MRD Bubble Warp 2

Two overlapping layers of bubbly noise warp the image for a richer, boiling distortion. Each layer has its own Amplitude, Size (full-resolution pixels), Detail and Shift Speed; Seed picks a different pattern.

`MRD_WarpBubble2` · [manifest](../effects/warp_bubble2/effect.toml)

<a id="warp_chroma"></a>

### MRD Chroma Warp

Splits the image into a spectrum of color bands and scales/rotates each one a little differently around Center, for rainbow fringes like a cheap lens or a prism. The From values apply to red, the To values to blue, with the colors in between blended across Bands; equal From and To leave the image unchanged.

`MRD_WarpChroma` · [manifest](../effects/warp_chroma/effect.toml)

<a id="warp_corner_pin"></a>

### MRD Corner Pin

Pins the layer's four corners to four points with true perspective, for placing footage onto screens, signs and other flat surfaces. Drag the corner points in the Composition panel; Edges picks what fills beyond the pinned shape, and Antialias smooths its edges.

`MRD_WarpCornerPin` · [manifest](../effects/warp_corner_pin/effect.toml)

<a id="pixel_mosh"></a>

### MRD Datamosh

A datamosh-style glitch: the frame is cut into Block Size blocks and Corruption percent of them pull their picture from elsewhere along a motion vector — a steady Flow in Flow Direction plus a swirling Turbulence (Turbulence Scale) — smeared into trails (Smear) with the colors split along the move (Chroma Split). The corrupted blocks change Glitch Rate times per second and the turbulence drifts at Evolve. Stateless: no frame history is used. Sizes are in full-resolution pixels.

`MRD_Datamosh` · [manifest](../effects/pixel_mosh/effect.toml)

<a id="distort"></a>

### MRD Distort

Warps the layer through a lens: every pixel is displaced along the slope of the lens height, like looking through shaped glass. The lens is the Lens layer's brightness (the layer itself when Lens is not set), smoothed by Lens Smooth — or, with Lens Source Noise, an evolving noise field (Noise Size, Noise Detail, Evolution, Evolution Speed). Refraction is in full-resolution pixels at full tilt.

`MRD_Distort` · [manifest](../effects/distort/effect.toml)

<a id="distort_blur"></a>

### MRD Distort Blur

Blurs the layer along the slope of a lens: each pixel is smeared from -Blur Length to +Blur Length along the lens tilt with Samples taps, so the blur follows the lens's shapes. The lens is the Lens layer's brightness (the layer itself when Lens is not set), smoothed by Lens Smooth — or, with Lens Source Noise, an evolving noise field (Noise Size, Noise Detail, Evolution, Evolution Speed). Blur Length is in full-resolution pixels at full tilt.

`MRD_DistortBlur` · [manifest](../effects/distort_blur/effect.toml)

<a id="distort_chroma"></a>

### MRD Distort Chroma

Warps only the color of the layer through a lens, leaving its brightness in place: the blue-difference and red-difference chroma are displaced by their own amounts (Cb Amount, Cr Amount, percent of Refraction), for a prismatic, textured-glass color fringe. The lens is the Lens layer's brightness (the layer itself when Lens is not set), smoothed by Lens Smooth — or, with Lens Source Noise, an evolving noise field (Noise Size, Noise Detail, Evolution, Evolution Speed). Refraction is in full-resolution pixels at full tilt.

`MRD_DistortChroma` · [manifest](../effects/distort_chroma/effect.toml)

<a id="distort_rgb"></a>

### MRD Distort RGB

Warps the red, green and blue channels of the layer through a lens by different amounts (percent of Refraction), splitting the image into colored fringes along the lens's shapes. The lens is the Lens layer's brightness (the layer itself when Lens is not set), smoothed by Lens Smooth — or, with Lens Source Noise, an evolving noise field (Noise Size, Noise Detail, Evolution, Evolution Speed). Refraction is in full-resolution pixels at full tilt.

`MRD_DistortRGB` · [manifest](../effects/distort_rgb/effect.toml)

<a id="warp_edge_stretch"></a>

### MRD Edge Stretch

Squeezes the middle of the picture back to its natural proportions and stretches the edges out to fill the frame — the classic fix for 4:3 footage placed in a 16:9 comp. Center Width is how much of the frame keeps the squeezed look; Squeeze is how much the center is narrowed.

`MRD_WarpEdgeStretch` · [manifest](../effects/warp_edge_stretch/effect.toml)

<a id="warp_fisheye"></a>

### MRD Fisheye

Bulges the image out from Center like a fisheye lens (positive Amount) or pinches it inward (negative Amount). Radius is a percentage of the frame's half-diagonal; beyond it the image is untouched. Edges picks what shows where the lens pulls in space from outside the frame.

`MRD_WarpFisheye` · [manifest](../effects/warp_fisheye/effect.toml)

<a id="flyeye_circles"></a>

### MRD Fly's Eye Circles

Covers the picture with round lenses on a honeycomb grid. Cell Size is the spacing between lenses (full-resolution pixels) and Circle Size how much of that spacing each lens fills; Background shows either nothing or the untouched picture between the lenses. Each cell is a little lens: Lens Zoom magnifies inside it, and Follow chooses between each lens showing what lies beneath it (100%) and every lens showing the same view around Source Center (0%).

`MRD_FlyEyeCircles` · [manifest](../effects/flyeye_circles/effect.toml)

<a id="flyeye_hex"></a>

### MRD Fly's Eye Hex

Breaks the picture into a honeycomb of hexagonal lenses, like an insect's compound eye. Cell Size is the spacing between lens centers in full-resolution pixels. Each cell is a little lens: Lens Zoom magnifies inside it, and Follow chooses between each lens showing what lies beneath it (100%) and every lens showing the same view around Source Center (0%).

`MRD_FlyEyeHex` · [manifest](../effects/flyeye_hex/effect.toml)

<a id="flyeye_rect"></a>

### MRD Fly's Eye Rect

Breaks the picture into a grid of rectangular lenses, like an insect's compound eye or a wall of glass blocks. Cell Width and Height are in full-resolution pixels. Each cell is a little lens: Lens Zoom magnifies inside it, and Follow chooses between each lens showing what lies beneath it (100%) and every lens showing the same view around Source Center (0%).

`MRD_FlyEyeRect` · [manifest](../effects/flyeye_rect/effect.toml)

<a id="hyper_zoom"></a>

### MRD Hyper Zoom

A push/pull zoom burst about Center: Push zooms in (positive) or out (negative) by up to Zoom Range stops, and Burst smears the image along the zoom — a fraction of the zoom's own motion, sampled with Samples taps — for a hyperspace-jump look; Spin twists the burst. Animate Push for the move.

`MRD_HyperZoom` · [manifest](../effects/hyper_zoom/effect.toml)

<a id="infinite_zoom"></a>

### MRD Infinite Zoom

Zooms into endlessly repeating copies of the layer (a Droste effect): copies scaled by Copy Scale nest about Center, and Zoom (in copies — animate it) glides through them seamlessly. Works best with transparent edges (a clock, a plate: set Smaller in Front off) or a transparent center (a picture frame: on). Spin turns each copy relative to the next.

`MRD_InfiniteZoom` · [manifest](../effects/infinite_zoom/effect.toml)

<a id="kaleido_diamonds"></a>

### MRD Kaleido Diamonds

Reflects the image into a grid of mirrored diamonds (a square grid stood on its corners). Size is the diamond's edge in full-resolution pixels; Mirror Rotation turns the grid. The Inside controls turn and zoom the source before it is reflected, and Source Center picks which part of the picture feeds the pattern.

`MRD_KaleidoDiamonds` · [manifest](../effects/kaleido_diamonds/effect.toml)

<a id="kaleido_octagons"></a>

### MRD Kaleido Octagons

Reflects the image into an octagonal pattern of right-triangle mirrors — eight-fold symmetry around every tile center. Size is the tile edge in full-resolution pixels; Mirror Rotation turns the pattern. The Inside controls turn and zoom the source before it is reflected, and Source Center picks which part of the picture feeds the pattern.

`MRD_KaleidoOctagons` · [manifest](../effects/kaleido_octagons/effect.toml)

<a id="kaleido_polar"></a>

### MRD Kaleido Polar

Wraps the image around Center into a disk and reflects it in rings, as if seen down a mirrored tube. Radius (full-resolution pixels) is the width of each reflected ring and Repeats sets how many copies go around; Mirror Rotation turns the pattern. The Inside controls turn and zoom the source before it is reflected, and Source Center picks which part of the picture feeds the pattern.

`MRD_KaleidoPolar` · [manifest](../effects/kaleido_polar/effect.toml)

<a id="kaleido_radial"></a>

### MRD Kaleido Radial

A traditional mirror kaleidoscope: one pie slice of the image is repeated and mirrored all the way around Center. Slices sets how many mirrored slices fill the circle; Mirror Rotation turns them. The Inside controls turn and zoom the source before it is reflected, and Source Center picks which part of the picture feeds the pattern.

`MRD_KaleidoRadial` · [manifest](../effects/kaleido_radial/effect.toml)

<a id="kaleido_squares"></a>

### MRD Kaleido Squares

Reflects the image into a grid of mirrored squares. Size is the square's edge in full-resolution pixels; Mirror Rotation turns the grid. The Inside controls turn and zoom the source before it is reflected, and Source Center picks which part of the picture feeds the pattern.

`MRD_KaleidoSquares` · [manifest](../effects/kaleido_squares/effect.toml)

<a id="kaleido_triangles"></a>

### MRD Kaleido Triangles

Reflects the image through a grid of equilateral-triangle mirrors, like the classic three-mirror kaleidoscope. Size is the triangle edge in full-resolution pixels; Mirror Rotation turns the mirror grid. The Inside controls turn and zoom the source before it is reflected, and Source Center picks which part of the picture feeds the pattern.

`MRD_KaleidoTriangles` · [manifest](../effects/kaleido_triangles/effect.toml)

<a id="warp_magnify"></a>

### MRD Magnify

A glass lens that magnifies an elliptical area around Center. Radius is in full-resolution pixels (Lens Width and Height stretch it), Magnification sets the zoom inside, and Softness blends the rim back into the surrounding image like the edge of real glass.

`MRD_WarpMagnify` · [manifest](../effects/warp_magnify/effect.toml)

<a id="warp_perspective"></a>

### MRD Perspective

Tilts the layer in 3D space as if it were a card seen through a camera. Tilt, Swing and Roll rotate it about its horizontal, vertical and viewing axes; Z Distance sets the camera distance as a percentage of the frame diagonal (smaller = stronger perspective); Center is where the card's middle lands. Edges Repeat or Mirror tile the plane to the horizon.

`MRD_WarpPerspective` · [manifest](../effects/warp_perspective/effect.toml)

<a id="warp_polar"></a>

### MRD Polar Warp

Wraps the image into a disk (Rect to Polar) or unrolls a disk back into a rectangle (Polar to Rect). The picture's height maps between Inner and Outer Radius (percent of half the frame's shorter side) and its width runs clockwise from 12 o'clock around Center; Repeats tiles it around the circle and Angle turns it.

`MRD_WarpPolar` · [manifest](../effects/warp_polar/effect.toml)

<a id="warp_puddle"></a>

### MRD Puddle

Concentric ripples spreading from Center, like a drop hitting water. Amplitude and Wavelength are in full-resolution pixels; the ripples live between Inner and Outer Radius, fading in and out over the softness widths. Phase Speed moves the rings outward automatically (degrees per second).

`MRD_WarpPuddle` · [manifest](../effects/warp_puddle/effect.toml)

<a id="warp_puff"></a>

### MRD Puff

Swells the bright parts of the image and shrinks the dark parts, as if the picture were a sheet of rubber inflated by its own brightness (negative Amount does the opposite). Amount is the largest push in full-resolution pixels; Smoothness sets how broad a brightness change it responds to.

`MRD_WarpPuff` · [manifest](../effects/warp_puff/effect.toml)

<a id="warp_tile_scramble"></a>

### MRD Tile Scramble

Breaks the picture into tiles that each show the image shifted by a random amount, like a wall of small, slightly misaligned mirrors. Tile Width/Height and Amount are in full-resolution pixels; Flip Tiles also mirrors tiles at random; Seed reshuffles.

`MRD_WarpTileScramble` · [manifest](../effects/warp_tile_scramble/effect.toml)

<a id="warp_transform"></a>

### MRD Transform Warp

Moves, scales, rotates and skews the layer around an Anchor Point, with a choice of what fills the space left behind: transparency, repeated tiles, mirrored tiles, or held edge pixels. Scale Width and Height stretch each axis. Antialias smooths edges when the image is shrunk or rotated.

`MRD_WarpTransform` · [manifest](../effects/warp_transform/effect.toml)

<a id="warp_vortex"></a>

### MRD Vortex

Twists the image into a whirlpool around Center. Twist is the rotation at the very center, easing to none at Radius (full-resolution pixels); Angle Offset rotates the whole image as well. Twist Speed spins the vortex automatically over time, in degrees per second.

`MRD_WarpVortex` · [manifest](../effects/warp_vortex/effect.toml)

<a id="warp_repeat"></a>

### MRD Warp Repeat

Transforms the layer several times and averages the copies: Repeats copies run from the From transformation to the To transformation (scale, rotation and offset about Center), so a few repeats give distinct echoes and many give a smooth motion smear. From and To describe transformations in space, not time. Offsets are in full-resolution pixels.

`MRD_WarpRepeat` · [manifest](../effects/warp_repeat/effect.toml)

<a id="warp_mirror"></a>

### MRD Warped Mirror

A warped mirror: one side of an axis (through Axis Point at Axis Angle; Mirror Side picks which) shows the other side reflected, its depth stretched by Stretch and rippled along the axis like a reflection in moving water — Ripple Amplitude and Ripple Wavelength in full-resolution pixels, growing with distance from the axis by Ripple Growth, moving with Ripple Speed.

`MRD_WarpMirror` · [manifest](../effects/warp_mirror/effect.toml)

<a id="warp_drops"></a>

### MRD Water Drops

Concentric waves spreading from up to six drop centers, like rain on a pond: each drop's rings displace the layer radially, scaled by its Strength and fading with distance (Decay). Amplitude and Wavelength are in full-resolution pixels; Phase Speed moves the rings outward over time; Seed staggers the drops' phases. (The catalog's WarpDrops finds centers in a Centers layer; here they are placed points.) With Centers From: Centers Layer, the drops sit on the bright spots of the Centers layer instead (black with white dots works best): each spot brighter than Center Threshold starts waves, as strong as its brightness above the threshold, up to Drops of them.

`MRD_WarpDrops` · [manifest](../effects/warp_drops/effect.toml)

<a id="warp_waves"></a>

### MRD Waves

Ripples the image with a sine wave. Amplitude and Wavelength are in full-resolution pixels; Direction sets the way the waves travel, and Wave Type chooses sideways (Transverse) or back-and-forth (Longitudinal) motion. Phase Speed moves the waves automatically, in degrees per second — or animate Phase by hand.

`MRD_WarpWaves` · [manifest](../effects/warp_waves/effect.toml)

<a id="warp_waves2"></a>

### MRD Waves 2

Two overlapping sine-wave ripples for richer, water-like motion. Each set has its own Amplitude, Wavelength (full-resolution pixels), Direction, Phase and Phase Speed; Wave Type chooses sideways or back-and-forth displacement for both.

`MRD_WarpWaves2` · [manifest](../effects/warp_waves2/effect.toml)


## Light

<a id="glow_aura"></a>

### MRD Aura Glow

Draws colored aura lines around the bright parts of the layer: the glow field spreading from areas above Threshold is contoured into lines that follow its falloff, colored by a cycling palette. Width sets how far the aura reaches (full-resolution pixels); Frequency the number of lines; Sharpness how thin they are; Color Cycles how fast the colors change across them. Phase shifts the lines outward, and Phase Speed animates them.

`MRD_GlowAura` · [manifest](../effects/glow_aura/effect.toml)

<a id="aurora"></a>

### MRD Aurora

Northern lights: a curtain of light hangs from a curve through four points (Point 1..4, left to right), rippling along its length (Ripple Amplitude, Ripple Wavelength, Ripple Speed) and rising Curtain Height into the sky in folded rays (Fold Size, Fold Speed), shading from Bottom Color to Top Color. Sizes are in full-resolution pixels.

`MRD_Aurora` · [manifest](../effects/aurora/effect.toml)

<a id="bokeh_lights"></a>

### MRD Bokeh Lights

Scatters defocused bokeh lights over the layer: a jittered grid of Cell Size (full-resolution pixels) holds a bokeh with probability Density. Each disc (or iris polygon with Iris Blades 3-12) has Size radius varied by Size Variation, a soft edge and a brighter rim, and a color mixed between Color A and Color B. Twinkle and Drift animate the field; Seed picks another layout.

`MRD_BokehLights` · [manifest](../effects/bokeh_lights/effect.toml)

<a id="caustics"></a>

### MRD Caustics

Underwater caustics: light refracted through a rippling surface of traveling waves focuses into bright, shifting filaments. Wave Size (full-resolution pixels) and Waves shape the surface, Focus sets how strongly it concentrates the light (higher = sharper, busier networks), Sharpness and Max Brightness shape the filaments. Multiply lights the layer (Ambient is the unlit level); Add lays only the focused light over it. Speed animates the waves; Evolution offsets them.

`MRD_Caustics` · [manifest](../effects/caustics/effect.toml)

<a id="edge_rays"></a>

### MRD Contour Rays

Beams of light emitted from the edges of the layer — its contrast edges and silhouette — radiating away from Center in Tint's color. Edge Gain strengthens faint edges and Edge Threshold ignores the weakest; Ray Length, Falloff and Samples shape the beams. An optional Matte layer scales the rays by where they start: Matte Type Scale uses its brightness, Color also tints the rays by the matte's colors region by region.

`MRD_ContourRays` · [manifest](../effects/edge_rays/effect.toml)

<a id="glow_darks"></a>

### MRD Dark Glow

Areas darker than Threshold are blurred and laid back over the layer, darkening their surroundings for a deep, smoky look; past the layer's edges the darkness spreads as smoke. Width sets the spread (full-resolution pixels) and Darkness the strength.

`MRD_GlowDarks` · [manifest](../effects/glow_darks/effect.toml)

<a id="glow_distance"></a>

### MRD Distance Glow

Glows outward from every edge where the brightness crosses Threshold, into the darker side, equally bright whatever the source's brightness — best on dark backgrounds. Width sets how far the glow reaches (full-resolution pixels); Softness feathers the threshold. The glow takes the source's colors, or Glow Color when Use Source Color is off.

`MRD_GlowDistance` · [manifest](../effects/glow_distance/effect.toml)

<a id="edge_flash"></a>

### MRD Edge Flash

Composites this layer (the Front) over the Back layer with light flashing between them, as if exposed on film together: the Front's highlights glow out onto the Back around its edges, and the Back's highlights glow in over the Front's edges. Threshold and Knee pick the light (in the Glow Color); Front Width / Back Width set each glow's size (full-resolution pixels) and Front Flash / Back Flash its strength; Intensity scales both, added or screened (Glow Only shows just the flashes).

`MRD_EdgeFlash` · [manifest](../effects/edge_flash/effect.toml)

<a id="glow_edges"></a>

### MRD Edge Glow

Glows from the edges of the layer — its internal contrast edges and its silhouette — in a chosen color, so thin and small objects glow as much as large ones and the source's colors do not tint the light. Edge Threshold ignores faint edges, Edge Gain strengthens the rest; Width sets the glow spread (full-resolution pixels).

`MRD_GlowEdges` · [manifest](../effects/glow_edges/effect.toml)

<a id="energy_zap"></a>

### MRD Energy Zap

Electric lightning over the layer: Bolts crackle along a path — a straight line from Point 1 to Point 4, or a smooth spline through Points 1 to 4 — their ends spread by Vary Endpoint, jagged by Amplitude, Detail Size, Detail and Jaggedness, forking into Branches, and undulating at Wiggle Speed. A white-hot core sits in a colored glow. Loop Speed sends a Bolt Length stretch of lightning travelling along the path (times per second). Sizes are in full-resolution pixels.

`MRD_EnergyZap` · [manifest](../effects/energy_zap/effect.toml)

<a id="free_lens"></a>

### MRD Flare Designer

A lens flare you design element by element: up to six elements sit on the line from Light Position through Pivot — Position 0% on the light, 100% on the pivot, beyond either end too — each a Glow, a Disc, a Ring, a Polygon (Sides, Rotation), a Streak (along Rotation) or a Star (Sides rays), with its own Size (percent of a tenth of the frame diagonal x Scale), Softness, Intensity, Color and Dispersion (red and blue at different sizes, a rainbow fringe). The flare swings as the light moves; Brightness scales all of it, added over the layer (or alone with Glow Only).

`MRD_FlareDesigner` · [manifest](../effects/free_lens/effect.toml)

<a id="flashbulbs"></a>

### MRD Flashbulbs

Paparazzi flashbulbs: flashes pop at random places inside the Area at Rate per second (Probability thins them out) and decay over Duration seconds, each a hot core with a soft glow of Size (percent of the frame diagonal). Pop briefly lifts the whole layer's exposure with each flash. Deterministic from Seed and the time — the same frame always renders the same flashes.

`MRD_Flashbulbs` · [manifest](../effects/flashbulbs/effect.toml)

<a id="glare"></a>

### MRD Glare

Glare around the brightest parts of the layer: star-shaped streaks (Points, Length, Rotation, Taper) plus a rainbow halo ring of Halo Radius (full-resolution pixels) whose color channels spread apart by Halo Dispersion, the way lens elements scatter a strong light. Streak Color picks source-tinted or rainbow streaks.

`MRD_Glare` · [manifest](../effects/glare/effect.toml)

<a id="glint"></a>

### MRD Glint

Turns the brightest points of the layer into star-shaped sparkles. Every pixel above Threshold throws Points rays of Length (full-resolution pixels), angled by Rotation, which thin out toward their tips at a rate set by Taper. The rays take the source's color multiplied by Tint. The effect reads best on a dark picture with a few small highlights.

`MRD_Glint` · [manifest](../effects/glint/effect.toml)

<a id="glow"></a>

### MRD Glow

Makes bright areas bloom. Pixels above Threshold are extracted, softened by Width, scaled by Intensity, and layered back with Add or Screen blending. The glow spreads naturally past the layer's edges and fades out with the blur.

`MRD_Glow` · [manifest](../effects/glow/effect.toml)

<a id="hotspot_flare"></a>

### MRD Hotspot Flare

MRD Lens Flare that finds its own light: every frame the flare's light sits on the brightest spot of the layer (its brightness averaged over Spot Size, searched on a grid set by Accuracy and refined to a weighted centroid), moved by Track Offset X / Y (full-resolution pixels). The flare fades out when the brightest spot is dimmer than Min Brightness (0: never). The glow, streak, rays, halo and ghosts work as in MRD Lens Flare, with the ghosts along the line from the light through Flare Center. Flares puts one flare on each of up to four bright spots — each at least Separation (percent of the layer width) from the brighter ones — their lights added together, each dimmed by the square of its spot's brightness relative to the brightest.

`MRD_HotspotFlare` · [manifest](../effects/hotspot_flare/effect.toml)

<a id="hotspot_glows"></a>

### MRD Hotspot Glows

Places up to four glowing hotspots over the layer, each with its own Position, Size (the glow's spread, full-resolution pixels), Intensity and Color. Core adds a small, hotter center to every spot.

`MRD_HotspotGlows` · [manifest](../effects/hotspot_glows/effect.toml)

<a id="hotspots"></a>

### MRD Hotspots

Finds the hotspots: the areas of the layer brighter than Threshold, with the layer's own colors — a bright orange lamp stays orange, never washed toward white or grey. Each pixel's three channels are scaled by one common factor, so hue and saturation are unchanged. Mode Extract keeps those areas as they are and fades everything below Threshold to black (Softness sets the width of the roll-off); Stretch Contrast also stretches the hotspots' brightness from Threshold up to full, for more contrast in the highlights. Boost scales the result, and Amount blends it with the original. Use it to see the bright areas of a clip, to raise highlight contrast without changing color, or as a matte source for glows and flares. (The old placed-spot glows are MRD Hotspot Glows.)

`MRD_Hotspots` · [manifest](../effects/hotspots/effect.toml)

<a id="laser_beam"></a>

### MRD Laser Beam

A science-fiction blaster bolt: fired at Fire Time, the bolt (Bolt Length, percent of the path) travels from Source to Target in Travel Time seconds — a white-hot core in a colored glow — and can refire every Repeat Every seconds. Perspective narrows the beam toward the target. Travel Time 0 gives a continuous beam. Widths are in full-resolution pixels.

`MRD_LaserBeam` · [manifest](../effects/laser_beam/effect.toml)

<a id="glow_layered"></a>

### MRD Layered Glow

A high-quality multi-scale glow: up to four glow layers, each Layer Spread times wider than the last and weighted by Falloff, stack into a bright core with a long, natural halo. Threshold and Knee pick the light sources (Knee eases them in softly); Width is the first layer's size (full-resolution pixels); Tint colors the light.

`MRD_GlowLayered` · [manifest](../effects/glow_layered/effect.toml)

<a id="lens_flare"></a>

### MRD Lens Flare

A designer lens flare: a glow with a hot core at Light Position, an anamorphic streak, star rays, a dispersed rainbow halo ring, and a trail of polygonal or round ghosts along the line from the light through Flare Center (usually the frame center) — so the flare swings naturally as the light moves. Sizes are relative to Scale (percent of a tenth of the frame diagonal); Ghost Seed picks another ghost layout.

`MRD_LensFlare` · [manifest](../effects/lens_flare/effect.toml)

<a id="light_3d"></a>

### MRD Light 3D

Relights a 3D render with up to four point lights. The layer is the surface color (an ambient or diffuse pass) and the Normal Map layer gives the surface direction at each pixel (a normal pass rendered with it; Normal Map Y says whether its green channel points up, as in OpenGL, or down, as in DirectX) — without one the surface is flat. Each light has a Position over the image, a Height above it (full-resolution pixels), a Color and an Intensity; Lights sets how many are on. Diffuse and Specular scale the matte and shiny parts of the lighting, Shininess tightens the highlights, Falloff Distance dims lights with distance (0 = no falloff) and Ambient keeps unlit areas visible. Show Normals displays the decoded normals.

`MRD_Light3D` · [manifest](../effects/light_3d/effect.toml)

<a id="light_leaks"></a>

### MRD Light Leaks

Film-camera light leaks: up to four large soft blobs of light enter from the frame edges and wander, breathe and change color between Color A and Color B as the clip plays (Speed; Evolution offsets the animation). Organic breaks the blobs up into streaky, uneven light. Blend screens (never clips) or adds the leak over the layer.

`MRD_LightLeaks` · [manifest](../effects/light_leaks/effect.toml)

<a id="light_rays"></a>

### MRD Light Rays

Beams of light stream from the bright parts of the layer, radiating away from Center like light through haze. Threshold and Knee pick which areas emit; Ray Length is how far toward Center each pixel gathers light (percent of the distance), Falloff fades the beams along their length, Samples sets their smoothness. The rays take the source's colors, tinted by Tint.

`MRD_LightRays` · [manifest](../effects/light_rays/effect.toml)

<a id="zap_from"></a>

### MRD Lightning From Edges

Shoots lightning outward from the edges of the objects in the From Object layer, over this layer. The edges are where From Object's alpha (or luma, Edges From) changes by more than Threshold across Blur Object pixels; each of the Bolts starts at a random edge point (Seed; Endpoint Rate picks new ones that many times a second) and runs up to Bolt Length away from the object, turned off the edge's normal by up to Spread. The bolts crackle like MRD Energy Zap — Amplitude, Detail Size, Detail, Jaggedness, Wiggle Speed — with a white core in a colored glow, fading toward their tips. Show Edges to tune Threshold and Blur Object. Sizes are in full-resolution pixels.

`MRD_LightningFromEdges` · [manifest](../effects/zap_from/effect.toml)

<a id="zap_to"></a>

### MRD Lightning To Edges

Forks lightning from Source Point to the edges of the objects in the To Object layer, over this layer. The edges are where To Object's alpha (or luma, Edges From) changes by more than Threshold across Blur Object pixels; each of the Bolts picks a random edge point (Seed; Endpoint Rate picks new ones that many times a second). The bolts crackle like MRD Energy Zap — Amplitude, Detail Size, Detail, Jaggedness, Wiggle Speed — with a white core in a colored glow. Show Edges to tune Threshold and Blur Object. Sizes are in full-resolution pixels.

`MRD_LightningToEdges` · [manifest](../effects/zap_to/effect.toml)

<a id="muzzle_flash"></a>

### MRD Muzzle Flash

A procedural muzzle flash at Position pointing along Direction: a hot core and a burst of irregular flame rays, stretched forward, colored from Inner through Mid to Outer. Each frame gets a new random burst; Probability sets the chance a frame flashes at all (for bursts of fire). Size is in full-resolution pixels.

`MRD_MuzzleFlash` · [manifest](../effects/muzzle_flash/effect.toml)

<a id="night_sky"></a>

### MRD Night Sky

The real night sky: the 5,000 stars visible to the naked eye (the Yale Bright Star Catalogue, to magnitude 6), placed where they are for a Location (a city, or Custom Latitude / Longitude / UTC Offset) at a local Year, Month, Day, Hour and Minute, so the constellations appear where expected. Animate Minute (it may run past 60) and the sky turns realistically, rising in the east and setting in the west. The view looks toward View Azimuth (0 North, 90 East) at View Altitude above the horizon, with a Field of View across the layer width (Fisheye for all-sky views up to 180 degrees). Magnitude Limit sets how faint a star still shows (about 3 in a city, 6 under a dark sky); bright stars are drawn larger, colored by their temperature (Star Color), twinkle (more near the horizon) and dim toward the horizon (Extinction). Mode draws the stars over the layer or renders a sky with a horizon glow and the ground. City times are standard time: add an hour for daylight saving.

`MRD_NightSky` · [manifest](../effects/night_sky/effect.toml)

<a id="glow_noise"></a>

### MRD Noise Glow

A glow from areas above Threshold, broken up by a solid noise texture for a grainy, fizzing light. Noise Size (full-resolution pixels) and Noise Contrast shape the texture; two noise layers slide over each other at Spread Speed (pixels per second), and Jitter Rate re-randomizes the noise that many times per second.

`MRD_GlowNoise` · [manifest](../effects/glow_noise/effect.toml)

<a id="glow_orthicon"></a>

### MRD Orthicon Glow

The 'dark glow' of old image-orthicon TV cameras: the image darkens in a halo around parts brighter than Threshold, while the bright parts themselves stay. Width sets the halo size (full-resolution pixels), Darkness its depth, Softness feathers the threshold.

`MRD_GlowOrthicon` · [manifest](../effects/glow_orthicon/effect.toml)

<a id="prism_lens"></a>

### MRD Prism Lens

Shoots the layer through a faceted prism filter: outside a clear center (Clear Radius), Facets wedges around Center each show the image shifted outward by Shift (full-resolution pixels), split into color by Dispersion, with facet edges softened by Edge Softness. Mix blends with the plain image.

`MRD_PrismLens` · [manifest](../effects/prism_lens/effect.toml)

<a id="glint_rainbow"></a>

### MRD Rainbow Glint

Star-shaped glints in rainbow colors: bright spots streak into Points rays whose hue changes along their Length (full-resolution pixels). Color Cycles sets how many rainbows fit in a streak and Shift Out slides the colors outward along it.

`MRD_GlintRainbow` · [manifest](../effects/glint_rainbow/effect.toml)

<a id="glow_rainbow"></a>

### MRD Rainbow Glow

Rainbow-colored glows spreading from every edge where the brightness crosses Threshold into the darker side; the hue changes with distance from the edge. Width sets the reach (full-resolution pixels), Color Cycles how many rainbows fit in it, Phase rotates the colors and Phase Speed animates them.

`MRD_GlowRainbow` · [manifest](../effects/glow_rainbow/effect.toml)

<a id="relight"></a>

### MRD Relight

Relights the layer with one or two colored point lights hanging above it: surface normals come from the Height layer's brightness (a Z or height pass — or the layer's own brightness, normal-from-luma), scaled by Bump Height and smoothed by Height Smooth; each light (Position, Height, Color, Intensity) shades by incidence with distance falloff (Falloff Distance, full-resolution pixels) and adds specular highlights (Specular, Shininess). Ambient keeps unlit areas visible.

`MRD_Relight` · [manifest](../effects/relight/effect.toml)

<a id="glow_rings"></a>

### MRD Ring Glow

Glows of colored rings around the bright parts of the layer: each color channel forms a ring at its own distance (Red/Green/Blue Radius, full-resolution pixels) with a shared Thickness, so the rings separate into color. Width Rel X and Y stretch the rings horizontally or vertically (percent).

`MRD_GlowRings` · [manifest](../effects/glow_rings/effect.toml)

<a id="sparkles"></a>

### MRD Sparkles

A field of twinkling star glints: a jittered grid of Cell Size (full-resolution pixels) holds a sparkle with probability Density; each flashes on and off (Twinkle Speed, Twinkle Sharpness) as a hot core with 4 or 8 tapering rays of up to Size. Bright Areas limits the sparkles to where the layer is brighter than that level; a Matte layer limits them to where the matte is on (its luma or alpha, per Matte Channel) — each sparkle weighted by the matte at its center, so none is cut by the matte's edge.

`MRD_Sparkles` · [manifest](../effects/sparkles/effect.toml)

<a id="sparkles_color"></a>

### MRD Sparkles Color

A field of twinkling star glints in varying colors: like MRD Sparkles, but each sparkle gets its own hue (Color Amount mixes from white to full color). Bright Areas limits the sparkles to where the layer is brighter than that level; a Matte layer limits them to where the matte is on (its luma or alpha, per Matte Channel) — each sparkle weighted by the matte at its center, so none is cut by the matte's edge.

`MRD_SparklesColor` · [manifest](../effects/sparkles_color/effect.toml)

<a id="spotlight"></a>

### MRD Spotlight

Lights the layer with one or two spotlights: each light hangs Height (full-resolution pixels) above its Position and points at Aim; the cone of Beam angle (edges softened by Softness) falls on the image with realistic incidence shading and distance falloff (Falloff: 0 none, 2 physical). Ambient lights the whole layer evenly. The light multiplies the layer's colors.

`MRD_Spotlight` · [manifest](../effects/spotlight/effect.toml)

<a id="star_field"></a>

### MRD Star Field

A night sky: two layers of stars (the second finer and denser) on a jittered grid of Star Spacing (full-resolution pixels), with Density, a brightness spread (Brightness Falloff: higher = fewer bright stars), color temperature variation, twinkle and drift, plus an optional soft nebula haze. Mode adds the stars over the layer, or renders an opaque sky that replaces it.

`MRD_StarField` · [manifest](../effects/star_field/effect.toml)

<a id="streaks"></a>

### MRD Streaks

Smears the highlights of the layer along a path and lays the smear back over the picture, for a long-exposure trail or a soft beam of light. Threshold and Knee choose which highlights take part. The smear travels from the From transformation to the To transformation (scale, rotation and offset about Center); both are positions along the smear, not moments in time. Intensity and Tint set the brightness and color of what is added.

`MRD_Streaks` · [manifest](../effects/streaks/effect.toml)

<a id="z_glow"></a>

### MRD Z Glow

Glows the bright parts of the layer by different amounts according to depth. Depth Source chooses where the depth comes from: Depth Layer (only the Depth layer: with none connected there is no depth and nothing glows), Layer Brightness (the Depth layer, else this layer's own brightness: the original behavior and the default), Estimated (Classic) (the depth engine's multi-cue estimate of this layer's own video, as MRD Depth Estimate at its default settings, averaged over five frames) or Estimated (AI) (a neural network, Depth Anything V2 Small through Core ML: it copes with smoke, interiors and flat scenes the Classic cues cannot; Apple silicon / macOS, needs its model file, and while the model is missing the Depth Source label says so and the Classic estimate is used instead). With an Estimated source the Depth layer is greyed out and the depth is far = white, so leave Depth Is on Black Is Near or flip it to invert the estimate. Depth values from Near Depth to Far Depth are split into Depth Layers slices; each slice's highlights (above Threshold, eased in by Knee, in the Glow Color) glow with a width and brightness between Width Near / Brightness Near and Width Far / Brightness Far (a pixel between two slices glows with both). Width Red / Green / Blue scale the width per channel for colored fringes; Intensity sets the overall glow, added or screened over the layer (or alone, with Glow Only).

`MRD_ZGlow` · [manifest](../effects/z_glow/effect.toml)


## Stylize

<a id="auto_paint"></a>

### MRD Auto Paint

Repaints the layer with brush strokes (Stroke Length x Stroke Width), each carrying the image color at its center. Strokes sit on a jittered grid (Brush Size) and run along the image's edges (Follow Edges), at a fixed Angle or at random, turned by up to Angle Variation; Detail adds a finer layer of half-size strokes where the image is busy. Bristles streak each stroke (Bristle Density stripes), Color Variation varies their tone, Mix blends over the original. Sizes are in full-resolution pixels.

`MRD_AutoPaint` · [manifest](../effects/auto_paint/effect.toml)

<a id="band_pass"></a>

### MRD Band Pass

Keeps only a middle band of detail, for an X-ray or engraved look. The layer is blurred at two widths, Low Cutoff and High Cutoff (full-resolution pixels), and their difference becomes the picture: Contrast scales it and Gray sets the level it sits around. Detail finer than Low Cutoff and broader than High Cutoff drops out. Mono shows the result in luminance only.

`MRD_BandPass` · [manifest](../effects/band_pass/effect.toml)

<a id="cartoon"></a>

### MRD Cartoon

A cartoon look: colors are smoothed with an edge-preserving (bilateral) filter so flat areas flatten but edges stay crisp, optionally posterized into Levels, and dark outlines are drawn along the edges. Smoothness is in full-resolution pixels; Color Tolerance sets how different two colors may be and still blend.

`MRD_Cartoon` · [manifest](../effects/cartoon/effect.toml)

<a id="cartoon_paint"></a>

### MRD Cartoon Paint

A painted-cartoon look: the areas between the image's edges are filled with posterized brush strokes (Levels color steps per channel) and the edges get dark outlines (Outline). Strokes sit on a jittered grid (Brush Size) and run along the image's edges (Follow Edges), at a fixed Angle or at random, turned by up to Angle Variation; Detail adds a finer layer of half-size strokes where the image is busy. Bristles streak each stroke (Bristle Density stripes), Color Variation varies their tone, Mix blends over the original. Sizes are in full-resolution pixels.

`MRD_CartoonPaint` · [manifest](../effects/cartoon_paint/effect.toml)

<a id="chalk"></a>

### MRD Chalk

A chalk or pastel drawing: narrow strokes of the image's colors on Paper Color, broken up by the paper's tooth (Paper Grain) — lighter Pressure lets more paper show, especially at the stroke edges. Strokes sit on a jittered grid (Brush Size) and run along the image's edges (Follow Edges), at a fixed Angle or at random, turned by up to Angle Variation; Detail adds a finer layer of half-size strokes where the image is busy. Bristles streak each stroke (Bristle Density stripes), Color Variation varies their tone, Mix blends over the original. Sizes are in full-resolution pixels.

`MRD_Chalk` · [manifest](../effects/chalk/effect.toml)

<a id="crosshatch"></a>

### MRD Crosshatch

A pen-sketch crosshatch: the layer is divided into four tone bands, and each darker band adds another set of hand-drawn strokes (diagonal, the opposite diagonal, horizontal, vertical — all turned by Angle). Stroke Length and Stroke Jitter shape the overlapping pen strokes; Seed redraws them.

`MRD_Crosshatch` · [manifest](../effects/crosshatch/effect.toml)

<a id="digital_damage"></a>

### MRD Digital Damage

Simulates a corrupted digital stream: blocks of the picture (Block Size, full-resolution pixels) break at random — shifted from elsewhere, pixelized, flattened into quantized false colors, or turned to blocky noise, in proportions set by the four weights — and horizontal strips tear sideways. Density sets how many blocks break; Change Rate how often the damage re-rolls per second.

`MRD_DigitalDamage` · [manifest](../effects/digital_damage/effect.toml)

<a id="edges_directional"></a>

### MRD Directional Edges

Finds only the edges running along Direction: an edge's strength is scaled by how well it lines up, sharpened by Selectivity (1 = broad, higher = only near-exact alignment). Edge Smooth (full-resolution pixels) thickens the edges.

`MRD_DirectionalEdges` · [manifest](../effects/edges_directional/effect.toml)

<a id="edges_double"></a>

### MRD Double Edges

Detects edges twice for a double-stranded line: the edges of the edge map, so every contour in the layer becomes a pair of parallel strands. Edge Smooth (full-resolution pixels) thickens and softens the strands; Edge Gain sets their brightness.

`MRD_DoubleEdges` · [manifest](../effects/edges_double/effect.toml)

<a id="duotone"></a>

### MRD Duotone

Maps the image's brightness onto a blend between two colors — dark areas take the Dark color, bright areas the Light color. Balance shifts the blend toward either color.

`MRD_Duotone` · [manifest](../effects/duotone/effect.toml)

<a id="edge_colorize"></a>

### MRD Edge Colorize

Colors the layer's edges by their direction: the hue follows the angle of each edge's slope around the color wheel (turned by Hue Offset), the brightness its strength. Edge Smooth (full-resolution pixels) thickens the edges.

`MRD_EdgeColorize` · [manifest](../effects/edge_colorize/effect.toml)

<a id="edge_trace"></a>

### MRD Edge Trace

Outlines luminance edges. Strength scales the edge response; Output draws white lines on black, black lines on white, or brightens the edges over the original image. Alpha is preserved.

`MRD_EdgeTrace` · [manifest](../effects/edge_trace/effect.toml)

<a id="emboss"></a>

### MRD Emboss

Embosses the layer using the brightness of the Bumps layer as a relief map: slopes facing the light brighten, slopes facing away darken, flat areas keep their color. Bumps defaults to the layer itself; bright is raised. Bumps Smooth (full-resolution pixels) rounds the relief; Light Direction is where the light comes from. Output Gray Relief shows the lighting alone.

`MRD_Emboss` · [manifest](../effects/emboss/effect.toml)

<a id="emboss_distort"></a>

### MRD Emboss Distort

Embosses the layer and warps it through the Bumps relief as if through a lens: Distort (full-resolution pixels at full tilt; negative bends the other way) shifts the image along the relief's slopes. Bumps defaults to the layer itself; bright is raised. Bumps Smooth (full-resolution pixels) rounds the relief; Light Direction is where the light comes from.

`MRD_EmbossDistort` · [manifest](../effects/emboss_distort/effect.toml)

<a id="emboss_glass"></a>

### MRD Emboss Glass

Turns the Bumps relief into embossed glass: the layer is refracted through the relief (Distort), with a prismatic split of red and blue (Dispersion), diffuse shading and specular highlights. Bumps defaults to the layer itself; bright is raised. Bumps Smooth (full-resolution pixels) rounds the relief; Light Direction is where the light comes from.

`MRD_EmbossGlass` · [manifest](../effects/emboss_glass/effect.toml)

<a id="emboss_shiny"></a>

### MRD Emboss Shiny

Embosses the layer with a glossy lighting model: the Bumps relief is lit with diffuse shading plus specular highlights (Specular, Shininess, Highlight Color) where its slopes reflect the light toward the viewer. Bumps defaults to the layer itself; bright is raised. Bumps Smooth (full-resolution pixels) rounds the relief; Light Direction is where the light comes from.

`MRD_EmbossShiny` · [manifest](../effects/emboss_shiny/effect.toml)

<a id="etching"></a>

### MRD Etching

An etching / lithograph look from two sets of engraved lines whose thickness follows the layer's darkness: the first set covers all tones, the second (at Cross Angle to it) cuts in over the darker half. Lines Frequency sets the density (lines per 100 full-resolution pixels); Smooth Source evens the lines out.

`MRD_Etching` · [manifest](../effects/etching/effect.toml)

<a id="film_damage"></a>

### MRD Film Damage

Simulates damaged film: dust specks, hairs, scratches, stains, flicker and shake, each with its own controls, all changing frame by frame. Sizes and distances are in full-resolution pixels. Scratches wander slowly across the frame and break up; dust and hairs are new every frame; stains drift every couple of seconds.

`MRD_FilmDamage` · [manifest](../effects/film_damage/effect.toml)

<a id="flicker"></a>

### MRD Flicker

Scales the layer's brightness over time for a flickering effect, like an unstable light or old projector. Pattern picks random (smooth noise at Rate changes per second), a periodic wave at Rate, or both combined; Amount sets the swing. Color Flicker lets each channel drift independently for a flickering color cast. Seed picks another random pattern.

`MRD_Flicker` · [manifest](../effects/flicker/effect.toml)

<a id="halftone"></a>

### MRD Halftone

A black-and-white halftone: a screen of round dots at Angle whose size follows the layer's brightness — small dots in the highlights, merging into a checkerboard at mid-gray and into round holes in the shadows. Dot Size is the screen period in full-resolution pixels; Smooth Source removes detail first so the dots stay round. Dot and Paper colors are free.

`MRD_Halftone` · [manifest](../effects/halftone/effect.toml)

<a id="halftone_color"></a>

### MRD Halftone Color

A color print halftone: cyan, magenta and yellow dot screens (plus black with CMYK) at the classic 15 / 75 / 0 / 45 degree offsets from Angle, each sized by its ink's amount, printed on Paper Color. Dots RGB instead lays additive red, green and blue dots on black. Dot Size is the screen period in full-resolution pixels; Smooth Source removes detail first so the dots stay round.

`MRD_HalftoneColor` · [manifest](../effects/halftone_color/effect.toml)

<a id="halftone_rings"></a>

### MRD Halftone Rings

A duotone line screen of concentric rings around Center: each ring's line is as thick as the layer is dark there, drawn in Dark Color on Light Color. Ring Spacing is in full-resolution pixels; Smooth Source removes detail first so the lines stay even.

`MRD_HalftoneRings` · [manifest](../effects/halftone_rings/effect.toml)

<a id="jpeg_damage"></a>

### MRD JPEG Damage

Subjects the layer to JPEG compression artifacts and errors: each 8x8 block is transformed (DCT), its frequencies scaled and quantized, and rebuilt — blocking, ringing and color smearing grow as Quality drops. Block Scale enlarges the blocks (full-resolution pixels per cell) for more obvious artifacts; Low/Mid/High Frequency scale those bands before quantizing; Error Rate corrupts random blocks the way a damaged stream decodes, re-rolled Change Rate times per second.

`MRD_JpegDamage` · [manifest](../effects/jpeg_damage/effect.toml)

<a id="mosaic"></a>

### MRD Mosaic

Pixelates the image into square cells. Cell Size is in full-resolution pixels, so previews match the final render, and the grid stays locked to the layer frame. Each cell shows its center pixel for a crisp look; an averaged-cell mode is planned.

`MRD_Mosaic` · [manifest](../effects/mosaic/effect.toml)

<a id="mosaic_average"></a>

### MRD Mosaic Average

MRD Mosaic's cells filled with their AVERAGE color instead of the color at their center: smoother, flicker-free blocks for censoring and pixel-art looks. Cell Size is in full-resolution pixels; the grid is anchored to the layer, so it stays put in previews and partial renders, and cells over the layer's edge fade with the transparency they cover.

`MRD_MosaicAverage` · [manifest](../effects/mosaic_average/effect.toml)

<a id="oil_paint"></a>

### MRD Oil Paint

An oil-painting look: thick brush strokes (Stroke Length x Stroke Width) carrying the image color, with Impasto relief — the paint ridges and stroke bodies catch a light from Light Angle. Strokes sit on a jittered grid (Brush Size) and run along the image's edges (Follow Edges), at a fixed Angle or at random, turned by up to Angle Variation; Detail adds a finer layer of half-size strokes where the image is busy. Bristles streak each stroke (Bristle Density stripes), Color Variation varies their tone, Mix blends over the original. Sizes are in full-resolution pixels.

`MRD_OilPaint` · [manifest](../effects/oil_paint/effect.toml)

<a id="parallax_strips"></a>

### MRD Parallax Strips

Glass strips running along Direction break up the picture in three depth layers — nearer layers wider and faster — each strip showing the image shifted along it (Shift, full-resolution pixels) and bent across it like a lens (Refraction), with a bright rim (Highlight). Strip Size sets the spacing, Strip Width and Density how much of the frame they cover; Drift (plus Drift Speed per second) slides the layers across one another at their parallax rates. Amount fades the strips in, one after another as spread by Stagger, so 0% is the untouched layer.

`MRD_ParallaxStrips` · [manifest](../effects/parallax_strips/effect.toml)

<a id="pixel_sort"></a>

### MRD Pixel Sort

Sorts runs of pixels along horizontal or vertical lines: wherever the Sort By value (luminance, hue, saturation or brightness) lies between Threshold Low and Threshold High, the run of such pixels is reordered by that value (Ascending or Descending), in stretches of at most Span pixels (full-resolution, up to 64 at render size) whose boundaries are staggered line by line (Seed). Pixels are moved, never blended.

`MRD_PixelSort` · [manifest](../effects/pixel_sort/effect.toml)

<a id="posterize"></a>

### MRD Posterize

Reduces the image to a few flat levels per channel for a screen-print or poster look. Levels sets how many steps; Dither breaks up banding with a fixed fine noise pattern; Brightness Only posterizes the tones while keeping the original colors.

`MRD_Posterize` · [manifest](../effects/posterize/effect.toml)

<a id="pseudo_color"></a>

### MRD Pseudo Color

Colors the image by brightness, running the hue around the color wheel from dark to light — thermal-camera and false-color looks. Cycles sets how many times the hues repeat, Hue Offset rotates them, and Keep Brightness shades the colors by the original brightness.

`MRD_PseudoColor` · [manifest](../effects/pseudo_color/effect.toml)

<a id="quadtone"></a>

### MRD Quadtone

Maps the image's brightness onto four colors evenly spread from darkest to brightest, for rich posterized or print-like color grades.

`MRD_Quadtone` · [manifest](../effects/quadtone/effect.toml)

<a id="sketch"></a>

### MRD Sketch

A hand-drawn pencil sketch: outlines traced from the layer's edges (Outline Strength, Outline Threshold) plus two sets of jittered hatching strokes that darken with the tone. Line Spacing and Stroke Length are in full-resolution pixels, so the look holds at any resolution; Smooth Source simplifies detail first.

`MRD_Sketch` · [manifest](../effects/sketch/effect.toml)

<a id="solarize"></a>

### MRD Solarize

Inverts the tones brighter than Threshold, like the darkroom solarization effect. Softness blends gradually into the inversion; From Brightness flips whole colors based on their brightness instead of each channel on its own.

`MRD_Solarize` · [manifest](../effects/solarize/effect.toml)

<a id="grain_static"></a>

### MRD Static Grain

Adds color and/or monochrome random noise to every pixel, with no coherency between pixels — a raw sensor/video noise look (unlike film grain it is per rendered pixel, so it changes with the output resolution). Color Amplitude adds independent noise per channel, Mono Amplitude the same noise to all three; Animate draws new noise every frame; Seed picks another pattern.

`MRD_GrainStatic` · [manifest](../effects/grain_static/effect.toml)

<a id="stone_tiles"></a>

### MRD Stone Tiles

Rebuilds the layer as a mosaic of irregular stone tiles: each tile (about Tile Size across, its shape varied by Vary Shape) takes the image color at its center, varied by Color Variation and a rough surface Texture, with a Bevel lit from Light Angle, set in Grout of Grout Width and Grout Color. Mix blends over the original. Sizes are in full-resolution pixels.

`MRD_StoneTiles` · [manifest](../effects/stone_tiles/effect.toml)

<a id="tritone"></a>

### MRD Tritone

Maps the image's brightness onto three colors: Shadows, Midtones and Highlights. Midpoint sets which brightness gets the pure midtone color.

`MRD_Tritone` · [manifest](../effects/tritone/effect.toml)

<a id="tv_damage"></a>

### MRD TV Damage

Simulates a failing analog TV signal: the picture rolls vertically (Roll Speed / Roll Offset), wobbles sideways with bad sync, splits into offset red and blue, and is crossed by bright interference bars, snow and scanlines — the channel-change glitch look. Sizes are in full-resolution pixels; speeds per second.

`MRD_TVDamage` · [manifest](../effects/tv_damage/effect.toml)

<a id="vhs_damage"></a>

### MRD VHS Damage

Simulates a worn VHS tape: rows jitter sideways with tracking errors, a noisy tracking band rolls through the picture, the bottom lines skew at the head switch, and color smears to the side of the image with a lagging chroma shift. Snow adds tape noise; Saturation fades the color. Sizes are in full-resolution pixels.

`MRD_VHSDamage` · [manifest](../effects/vhs_damage/effect.toml)

<a id="zebra_tone"></a>

### MRD Zebra Tone

Turns brightness into repeating black-and-white bands, like contour lines or a hard solarization. Cycles sets how many bands span dark to light; Phase slides them; Phase Speed animates them (degrees per second).

`MRD_ZebraTone` · [manifest](../effects/zebra_tone/effect.toml)

<a id="zebra_tone_color"></a>

### MRD Zebra Tone Color

Turns each color channel into its own repeating bands, for psychedelic color contours. Cycles sets how many bands span each channel's range; Phase slides them; Phase Speed animates them (degrees per second).

`MRD_ZebraToneColor` · [manifest](../effects/zebra_tone_color/effect.toml)


## Generate

<a id="psyko_blobs"></a>

### MRD Acid Blobs

Combines the layer with a field of soft blobs and runs the mix through a cycling psychedelic palette. Source Mix and Blob Mix weight the two; Blob Size and Blob Softness shape the blobs (percent of Size). Palette Speed rotates the colors over time. Shift Speed drifts it, and Seed picks a new layout. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_AcidBlobs` · [manifest](../effects/psyko_blobs/effect.toml)

<a id="psyko_stripes"></a>

### MRD Acid Stripes

Combines the layer with a stripe pattern and runs the mix through a cycling psychedelic palette. Size is the stripe period (full-resolution pixels) and Stripe Angle its direction; Source Mix and Stripe Mix weight the two. Palette Speed rotates the colors over time. Shift Speed drifts it. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_AcidStripes` · [manifest](../effects/psyko_stripes/effect.toml)

<a id="texture_cells"></a>

### MRD Cells

Organic cellular shapes from a scattered-point (Worley) pattern: rounded cell bodies, cell walls, or distance shading. Cell Rotation turns every cell's center point around its cell (Rotate Speed animates it); Jitter sets how irregular the cells are. Evolution morphs the pattern (Evolution Speed animates it), Shift Speed drifts it, and Seed picks a new one. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TextureCells` · [manifest](../effects/texture_cells/effect.toml)

<a id="texture_chroma_spiral"></a>

### MRD Chroma Spiral

A fractal-noise texture pulled apart into color: the green and blue channels sample the noise twisted and scaled progressively further around Center, like a chroma warp spiraling out of a gray texture. Spiral sets the twist per Size of radius; Scale Step how much each channel is zoomed. Evolution animates the pattern (Evolution Speed runs it over time), Shift Speed drifts it, and Seed picks a new layout. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TextureChromaSpiral` · [manifest](../effects/texture_chroma_spiral/effect.toml)

<a id="clouds"></a>

### MRD Clouds

Generates soft fractal clouds. Size is the largest cloud feature in full-resolution pixels and Detail adds finer layers; Contrast and Brightness shape the tones. Evolution morphs the pattern (Evolution Speed animates it), Shift Speed drifts it, and Seed picks a new one. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_Clouds` · [manifest](../effects/clouds/effect.toml)

<a id="clouds_color"></a>

### MRD Color Clouds

Generates full-color clouds: an independent cloud pattern drives each of the red, green and blue channels, for soft multicolored blends. Evolution morphs the pattern (Evolution Speed animates it), Shift Speed drifts it, and Seed picks a new one. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_CloudsColor` · [manifest](../effects/clouds_color/effect.toml)

<a id="texture_flux"></a>

### MRD Flux Texture

Fluid, fluctuating patterns: fractal noise pushed around by a second noise field, from gentle liquid to cellular turbulence. Warp sets the push; animate Evolution for undulating motion. Evolution morphs the pattern (Evolution Speed animates it), Shift Speed drifts it, and Seed picks a new one. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TextureFlux` · [manifest](../effects/texture_flux/effect.toml)

<a id="texture_folded"></a>

### MRD Folded Texture

A texture like folded cloth or a turbulent liquid: warped noise folded back on itself into sharp creases. Folds sets how many creases; Warp how contorted they are. Evolution morphs the pattern (Evolution Speed animates it), Shift Speed drifts it, and Seed picks a new one. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TextureFolded` · [manifest](../effects/texture_folded/effect.toml)

<a id="gradient_multi"></a>

### MRD Gradient Multi

A smooth multi-color gradient across the frame from up to six control points (Points; each a Point and a Color): every pixel blends the colors by closeness, so each point's color is exact at the point and melts into its neighbors. Falloff sets how far each color reaches — low values blend broadly, high values give each point its own region. Blend Mode and Opacity combine the gradient with the layer (Normal lays it over; Multiply, Screen, Add and Overlay tint the layer and keep its alpha). Dither breaks up banding.

`MRD_GradientMulti` · [manifest](../effects/gradient_multi/effect.toml)

<a id="gradient_ramp"></a>

### MRD Gradient Ramp

A gradient of up to six color stops (Stops; each a Color and a Position along the gradient) from Start to End, as a Linear, Radial, Angular, Reflected or Diamond shape, blended Linear or Smooth between stops and optionally repeated or mirrored past End. Dither breaks up banding; Opacity blends the gradient over the layer.

`MRD_GradientRamp` · [manifest](../effects/gradient_ramp/effect.toml)

<a id="gradient_stops"></a>

### MRD Gradient Stops

A gradient of up to 16 colour stops from Start to End, as a Linear, Radial, Angular, Reflected or Diamond shape, edited on a gradient bar in the Effect Controls window: click the bar to add a stop, drag a marker to move it (drag it off the control and release to delete it, or Option-click it), double-click a marker or click the swatch to pick its colour with After Effects' own colour picker. Each stop has a colour and an opacity; the gradient blends Linear or Smooth between stops (alpha is blended premultiplied, so fading to a transparent stop never goes dark) and can repeat or mirror past End. The whole stop set keyframes: a gradient animates between keyframes stop by stop (stops are matched by order; a stop that exists only in one keyframe fades in on the other's curve). Dither breaks up banding; Opacity blends the gradient over the layer.

`MRD_GradientStops` · [manifest](../effects/gradient_stops/effect.toml)

<a id="grid"></a>

### MRD Grid

Draws a grid of lines over the layer, optionally rotated in 3D. Spacing and Line Width are in full-resolution pixels on the grid plane; Tilt, Swing and Roll turn the plane, Z Distance sets the camera distance (percent of the frame diagonal) and Horizon Fade fades far lines out. Shift moves the grid on its plane; Shift Speed drifts it. Color, Blend and Opacity composite it over the layer (Normal fills transparent areas).

`MRD_Grid` · [manifest](../effects/grid/effect.toml)

<a id="gradient_linear"></a>

### MRD Linear Gradient

Draws a smooth two-color gradient between Start and End and combines it with the layer: Normal replaces the picture (filling transparent areas when Fill Layer is on), while Multiply, Screen, Add and Overlay blend it in. Add Noise dithers away banding.

`MRD_GradientLinear` · [manifest](../effects/gradient_linear/effect.toml)

<a id="texture_loops"></a>

### MRD Loops

Overlapping loops: three scattered sets of rings drive the red, green and blue channels, so where loops cross their colors add. Red/Green/Blue Size scale each set relative to Size; Loop Radius and Thickness shape the rings (percent of a set's cell). Evolution pulses the ring radii, each set out of phase. Evolution animates the pattern (Evolution Speed runs it over time), Shift Speed drifts it, and Seed picks a new layout. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TextureLoops` · [manifest](../effects/texture_loops/effect.toml)

<a id="texture_micro"></a>

### MRD Micro Texture

A fine, bumpy surface lit from one side, like a material seen under an electron microscope. Light Angle sets where the light comes from; Bump sets the relief strength. Evolution morphs the pattern (Evolution Speed animates it), Shift Speed drifts it, and Seed picks a new one. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TextureMicro` · [manifest](../effects/texture_micro/effect.toml)

<a id="texture_moire"></a>

### MRD Moire

A moire interference texture: two sets of concentric rings added together. Size is the ring spacing (full-resolution pixels); the ring centers sit Separation apart along Separation Angle around Center. Ring Ratio scales the second set's spacing; Moire Phase offsets it and Moire Speed animates it, while Evolution moves the first set. Evolution animates the pattern (Evolution Speed runs it over time), Shift Speed drifts it. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TextureMoire` · [manifest](../effects/texture_moire/effect.toml)

<a id="luna"></a>

### MRD Moon

Renders the Moon over the layer: a lit sphere at Center, Radius full-resolution pixels across, with procedural seas (Maria), craters and fine Detail on its face (Seed and Rotation pick and turn the face). Phase runs from new (0%) through full (50%) back to new (100%) — waxing moons are lit from the right, waning from the left, and Terminator Angle turns the lighting. The surface follows the real Moon's lighting law, so a full moon looks flat and bright to its edge. Earthshine faintly lights the dark side; Glow adds an atmospheric halo around the disc (Glow Size, Glow Color) that brightens with the phase, and Haze tints the disc toward the Haze Color, as low in a hazy sky. Moon Only renders on transparency.

`MRD_Moon` · [manifest](../effects/luna/effect.toml)

<a id="texture_neurons"></a>

### MRD Neuron Texture

Thin glowing tendrils like nerve fibers, traced along the ridges of warped noise. Sharpness thins the strands; Warp tangles them; animate Evolution for living motion. Evolution morphs the pattern (Evolution Speed animates it), Shift Speed drifts it, and Seed picks a new one. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TextureNeurons` · [manifest](../effects/texture_neurons/effect.toml)

<a id="texture_noise_emboss"></a>

### MRD Noise Emboss

Embossed, shiny relief built from fractal noise, lit like a sculpted metal or plastic surface. Light Angle and Elevation position the light, Bump sets the relief, Shininess and Specular shape the highlights. Evolution morphs the pattern (Evolution Speed animates it), Shift Speed drifts it, and Seed picks a new one. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TextureNoiseEmboss` · [manifest](../effects/texture_noise_emboss/effect.toml)

<a id="texture_noise_paint"></a>

### MRD Noise Paint

A fractal-noise texture repainted with brush strokes: streaks follow a slowly turning flow field, like an auto-painted canvas. Stroke Length and Bristle Size (full-resolution pixels) shape the brushwork; Contrast sets the tonal range. Evolution animates the pattern (Evolution Speed runs it over time), Shift Speed drifts it, and Seed picks a new layout. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TextureNoisePaint` · [manifest](../effects/texture_noise_paint/effect.toml)

<a id="clouds_perspective"></a>

### MRD Perspective Clouds

Clouds laid on a plane receding in 3D, like a sky or ground seen at an angle. Tilt, Swing and Roll turn the plane; Z Distance sets the camera distance (percent of the frame diagonal); Horizon Fade softens detail toward the horizon (higher = a wider fade, 0 = none). Evolution morphs the pattern (Evolution Speed animates it), Shift Speed drifts it, and Seed picks a new one. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_CloudsPerspective` · [manifest](../effects/clouds_perspective/effect.toml)

<a id="texture_plasma"></a>

### MRD Plasma

An abstract electrical-plasma texture: interfering sine waves (one set radiating from Center) undulate as the phase advances. Size is the wavelength in full-resolution pixels. Phase (Evolution) animates the pattern (Evolution Speed runs it over time), Shift Speed drifts it. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TexturePlasma` · [manifest](../effects/texture_plasma/effect.toml)

<a id="clouds_psychedelic"></a>

### MRD Psychedelic Clouds

Swirling, domain-warped clouds made for the psychedelic palette: the colors cycle through the cloud tones, and Palette Speed rotates them over time. Warp sets how strongly the clouds swirl. Evolution morphs the pattern (Evolution Speed animates it), Shift Speed drifts it, and Seed picks a new one. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_CloudsPsychedelic` · [manifest](../effects/clouds_psychedelic/effect.toml)

<a id="gradient_radial"></a>

### MRD Radial Gradient

Draws a circular gradient from Inner Color at Center to Outer Color at Radius, with a smooth or linear falloff. Radius is a percentage of the frame's half-diagonal, so 100% reaches the corners from the center. Blend mixes the gradient over the layer; at 100% the output is the pure opaque gradient.

`MRD_GradientRadial` · [manifest](../effects/gradient_radial/effect.toml)

<a id="texture_ridges"></a>

### MRD Ridges

Ridged fractal noise: bright, swirling ridge lines at large scale with finer ridged detail layered on top. Swirl warps the ridges into flowing curves. Evolution morphs the pattern (Evolution Speed animates it), Shift Speed drifts it, and Seed picks a new one. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TextureRidges` · [manifest](../effects/texture_ridges/effect.toml)

<a id="shape"></a>

### MRD Shape

Draws a shape: circles, polygons, stars, flowers and swirled starfish. Points sets the number of lobes (0 = circle); Pointiness how deep the notches between them cut; Roundness fattens the lobes (high) or sharpens them to spikes (low); Swirl twists the shape more with distance from Center. Radius, Softness and Outline Width are in full-resolution pixels; Outline Width 0 fills the shape. Spin Speed rotates it over time. Color, Blend and Opacity composite it over the layer (Normal fills transparent areas).

`MRD_Shape` · [manifest](../effects/shape/effect.toml)

<a id="texture_spots"></a>

### MRD Spots

A field of round spots scattered on a jittered grid, gently warped by noise. Spot Size and Softness shape each spot; Warp distorts them; animate Evolution to make them wobble. Evolution morphs the pattern (Evolution Speed animates it), Shift Speed drifts it, and Seed picks a new one. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TextureSpots` · [manifest](../effects/texture_spots/effect.toml)

<a id="texture_tiles"></a>

### MRD Tiles

A repeating pattern of tiles: hexagons, triangles, diamonds or stars separated by grout. Morph rounds hexagons toward circles (negative values pinch them) or sharpens the star points; Grout sets the gap; Variation darkens tiles at random. Shift Speed drifts it, and Seed picks a new layout. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TextureTiles` · [manifest](../effects/texture_tiles/effect.toml)

<a id="clouds_tinted"></a>

### MRD Tinted Clouds

Generates clouds tinted by a second, larger color-noise pattern, so hues drift slowly across the cloud field. Color Scale sets the size of the color patches relative to the clouds; Color Strength how vivid they are. Evolution morphs the pattern (Evolution Speed animates it), Shift Speed drifts it, and Seed picks a new one. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_CloudsTinted` · [manifest](../effects/clouds_tinted/effect.toml)

<a id="clouds_vortex"></a>

### MRD Vortex Clouds

Clouds twisted into a whirlpool around Center. Twist is the rotation at the center, easing to none at Radius (full-resolution pixels); Twist Speed spins it over time. Evolution morphs the pattern (Evolution Speed animates it), Shift Speed drifts it, and Seed picks a new one. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_CloudsVortex` · [manifest](../effects/clouds_vortex/effect.toml)

<a id="texture_weave"></a>

### MRD Weave

Perpendicular woven strands passing over and under each other. Size is the strand spacing; Strand Noise sets the scale of the fiber variation along each strand (a multiple of Size) and Detail its roughness. Horizontal and Vertical Speed animate the two strand sets independently. Evolution animates the pattern (Evolution Speed runs it over time), Shift Speed drifts it, and Seed picks a new layout. Color Mode keeps the texture's own tones, makes it gray, maps it between two colors, or runs it through a cycling psychedelic palette; Blend and Opacity combine it with the layer.

`MRD_TextureWeave` · [manifest](../effects/texture_weave/effect.toml)


## Color

<a id="beauty"></a>

### MRD Beauty

Skin retouching: an internal skin matte — colors near Skin Color within Chroma Range, and between Luma Min and Luma Max — gets edge-preserving smoothing (Smoothing, Smoothness, Detail Tolerance), plus a Brightness lift and Warmth. Show Skin Mask to tune the matte. A Matte layer limits the effect to its bright areas (Matte Channel: its luma or alpha) — together with the skin detection, or alone with Skin Detection off.

`MRD_Beauty` · [manifest](../effects/beauty/effect.toml)

<a id="channel_shuffle"></a>

### MRD Channel Shuffle

Rebuilds the image's red, green, blue and alpha channels from any source channel — swap channels, copy luma into alpha, fill with black or white, or use inverted channels — with a scale and offset on each output.

`MRD_ChannelShuffle` · [manifest](../effects/channel_shuffle/effect.toml)

<a id="chroma_clamp"></a>

### MRD Chroma Clamp

Keeps color saturation under a limit — for broadcast-safe output or taming neon colors — and can also scale saturation and brightness or clamp brightness into a range. Max Chroma is a percentage of the most saturated possible color.

`MRD_ChromaClamp` · [manifest](../effects/chroma_clamp/effect.toml)

<a id="color_matrix"></a>

### MRD Color Matrix

Applies a 3x3 color matrix plus offsets: each output channel is a weighted mix of the input red, green and blue (in percent) plus an offset. Use it for channel mixing, color-space conversions or precise corrective grades; Amount blends with the original.

`MRD_ColorMatrix` · [manifest](../effects/color_matrix/effect.toml)

<a id="color_space"></a>

### MRD Color Space

Converts the layer from one color space to another: camera logs (ARRI LogC3 / LogC4, Sony S-Log3, Panasonic V-Log, RED Log3G10, Canon Log 2 / 3, Fujifilm F-Log, Apple Log, DaVinci Intermediate), ACES (2065-1, cg, cct, cc), display spaces (sRGB, Rec.709, Rec.2020, Rec.2100 PQ / HLG, Display P3, DCI-P3) and CIE XYZ. A built-in set of OpenColorIO's standard transforms (no external config file needed, so a project renders the same everywhere): the input's curve is undone, the colors move between the two gamuts (adapting the white point with Bradford or CAT02 when they differ, e.g. to and from ACES), and the output's curve is applied. Exposure (stops) scales the linear light in between. PQ treats 1.0 as 100 nits. No tone mapping: a scene-linear or log input converted to a display space can exceed 0 to 1 (Clamp keeps it in range). Amount blends with the original.

`MRD_ColorSpace` · [manifest](../effects/color_space/effect.toml)

<a id="color_tune"></a>

### MRD Color Tune

Adjusts hue, saturation, brightness, and contrast in one pass. Hue rotates colors around the wheel, Saturation scales color intensity (0 gives monochrome), Brightness shifts luminance, and Contrast expands or compresses it around middle gray. Alpha is preserved.

`MRD_ColorTune` · [manifest](../effects/color_tune/effect.toml)

<a id="dog_vision"></a>

### MRD Dog Vision

Shows the picture as a dog might see it: with two color receptors instead of three, reds and greens collapse toward yellows and browns while blues stay distinct. Amount blends with the original.

`MRD_DogVision` · [manifest](../effects/dog_vision/effect.toml)

<a id="color_gamma"></a>

### MRD Gamma

Applies a gamma curve to the image, overall and per channel. Values above 1 brighten the midtones, below 1 darken them; black and white stay put. Direction Remove Gamma applies the inverse curve (useful to undo a known gamma). Negative HDR values are mirrored rather than clipped.

`MRD_Gamma` · [manifest](../effects/color_gamma/effect.toml)

<a id="color_invert"></a>

### MRD Invert

Inverts the image. Channels chooses what flips: all color, a single channel, alpha, only the brightness (keeping hues), or only the colors (opposite hues, same brightness). Amount blends between the original and the inverted result.

`MRD_Invert` · [manifest](../effects/color_invert/effect.toml)

<a id="color_fuse"></a>

### MRD Look Blend

Combines up to three stylized looks into one grade. Each look (Teal and Orange, Bleach Bypass, Cross Process, Film Print, Day for Night, Sepia, Warm, Cool, Faded, Mono Contrast, Vintage, Bleak, Vivid, Noir, Neon, Golden Hour) works like a 3D LUT built for display colors: it is applied in the LUT Space, and Look 1, 2 and 3 run in order, each blended in by its Mix. Host Space says what the layer's colors are (for footage in a camera log or a linear project, pick it so the looks see the colors they expect); the colors are converted to the LUT Space (sRGB by default), graded, and converted back. Like a LUT, a look clips its input to 0 to 1 in the LUT Space. Amount blends the result with the original.

`MRD_LookBlend` · [manifest](../effects/color_fuse/effect.toml)

<a id="monochrome"></a>

### MRD Monochrome

Converts to black and white with adjustable channel weights, like shooting through a colored lens filter (more red darkens blue skies). The weights are normalized so overall brightness holds steady; Tint colors the result.

`MRD_Monochrome` · [manifest](../effects/monochrome/effect.toml)

<a id="threshold"></a>

### MRD Threshold

Converts the image to black and white by comparing luminance against Level. Softness widens the cutoff into a smooth ramp instead of a hard step, and Invert swaps black and white. Alpha is preserved.

`MRD_Threshold` · [manifest](../effects/threshold/effect.toml)

<a id="color_tint"></a>

### MRD Tint

Tints the shadows toward Tint Dark and the highlights toward Tint Light, blending between them by brightness. With Preserve Brightness on, the image keeps its own light and shade and only takes on the tint colors.

`MRD_Tint` · [manifest](../effects/color_tint/effect.toml)


## Film

<a id="bleach_bypass"></a>

### MRD Bleach Bypass

Simulates skipping the bleach step in film processing: silver stays in the image, giving harsher contrast and muted, desaturated color. Amount blends with the original; Contrast pushes the look further.

`MRD_BleachBypass` · [manifest](../effects/bleach_bypass/effect.toml)

<a id="deflicker"></a>

### MRD Deflicker

Removes brightness flicker: the layer is brightened or darkened to match the average of the frames around it (Window frames either side). Brightness is compared cell by cell over a grid — Cell Size is the cell width as a percentage of the frame (100% = one frame-wide correction; smaller cells also fix uneven flicker) — and the correction, smoothly interpolated between cells, is limited to Max Correction and blended by Strength. A Matte layer limits the measurement to its area (Matte Channel: its luma or alpha): the average brightness is kept constant there, and cells the matte misses are left alone. Each neighboring frame is measured through the matte at its own time, so the matte can move with the area it tracks.

`MRD_Deflicker` · [manifest](../effects/deflicker/effect.toml)

<a id="deflicker_color"></a>

### MRD Deflicker Color

Removes brightness and color flicker: red, green and blue are each matched to the average of the frames around it (Window frames either side), so color pumping settles too. Brightness is compared cell by cell over a grid — Cell Size is the cell width as a percentage of the frame (100% = one frame-wide correction; smaller cells also fix uneven flicker) — and the correction, smoothly interpolated between cells, is limited to Max Correction and blended by Strength. A Matte layer limits the measurement to its area (Matte Channel: its luma or alpha): the average brightness is kept constant there, and cells the matte misses are left alone. Each neighboring frame is measured through the matte at its own time, so the matte can move with the area it tracks.

`MRD_DeflickerColor` · [manifest](../effects/deflicker_color/effect.toml)

<a id="dust"></a>

### MRD Dust

Specks of dust and stray hairs drifting over the picture in pseudo-3D — three depth layers, nearer ones bigger and faster — flickering at their own rates. Tone makes them dark (dust on a print), light (dust on a negative) or both, with optional color variation. Change Every Frame gives classic per-frame film dust instead of drifting specks. Sizes and Drift Speed are in full-resolution pixels.

`MRD_Dust` · [manifest](../effects/dust/effect.toml)

<a id="field_remove"></a>

### MRD Field Remove

Removes video interlacing combs: rows of the dropped field (the other one from Keep Field) are rebuilt where they comb against the rows above and below by more than Threshold (0 = everywhere), so still, uncombed areas stay sharp. Method: Interpolate (edge-directed, follows diagonals), Blend (1-2-1 vertical) or Duplicate the row above. Show Matte displays where rows are rebuilt. Single-frame: combing stands in for motion.

`MRD_FieldRemove` · [manifest](../effects/field_remove/effect.toml)

<a id="film_burn"></a>

### MRD Film Burn

The look of film not running through the camera at speed: warm light bleeding in from the frame edge(s) (Sides), sprocket holes showing in the bled margin, dust and hair specks and grain that change every frame. Bleed Width is a percentage of the frame; sizes are in full-resolution pixels.

`MRD_FilmBurn` · [manifest](../effects/film_burn/effect.toml)

<a id="film_grain"></a>

### MRD Film Grain

Adds photographic grain. Amount sets the strength, Size grows the grain clumps (in full-resolution pixels, so previews match the final render), and Seed offsets the pattern. Animated re-randomizes the grain every frame; Monochrome applies one field to all channels, or disable it for subtle color grain. Alpha is untouched.

`MRD_FilmGrain` · [manifest](../effects/film_grain/effect.toml)

<a id="film_look"></a>

### MRD Film Look

A one-stop film look: soft focus (Softness over Soft Radius) with red halation around highlights above Halation Threshold, a film grade — Exposure (stops), Temperature / Tint, Contrast about the mid-grey, a Shoulder that rolls off the highlights, a Toe that lifts the blacks, Saturation and a colored Fade of the blacks — then a Vignette and mid-tone Grain (Grain Size, changing every frame). Strength mixes the whole look over the original. Sizes are in full-resolution pixels.

`MRD_FilmLook` · [manifest](../effects/film_look/effect.toml)

<a id="film_strip"></a>

### MRD Film Strip

Puts the picture on a strip of film: sprocket holes run down margins on both sides, the film can slip by Roll frames (animate it, or give Roll Speed) with frame lines between the frames, and Gate Weave jitters the picture every frame like a loose projector gate. Hole sizes are in full-resolution pixels; holes can be transparent or a color.

`MRD_FilmStrip` · [manifest](../effects/film_strip/effect.toml)

<a id="flicker_match"></a>

### MRD Flicker Match

Matches the layer's brightness to the Reference layer — e.g. a stable, graded shot of the same scene — to take out flicker or exposure drift. Brightness is compared cell by cell over a grid — Cell Size is the cell width as a percentage of the frame (100% = one frame-wide correction; smaller cells also fix uneven flicker) — and the correction, smoothly interpolated between cells, is limited to Max Correction and blended by Strength. A Matte layer limits the measurement to its area (Matte Channel: its luma or alpha) on both the layer and the Reference; cells the matte misses are left alone.

`MRD_FlickerMatch` · [manifest](../effects/flicker_match/effect.toml)

<a id="flicker_match_color"></a>

### MRD Flicker Match Color

Matches the layer's red, green and blue levels to the Reference layer, taking out color flicker as well as brightness drift. Brightness is compared cell by cell over a grid — Cell Size is the cell width as a percentage of the frame (100% = one frame-wide correction; smaller cells also fix uneven flicker) — and the correction, smoothly interpolated between cells, is limited to Max Correction and blended by Strength. A Matte layer limits the measurement to its area (Matte Channel: its luma or alpha) on both the layer and the Reference; cells the matte misses are left alone.

`MRD_FlickerMatchColor` · [manifest](../effects/flicker_match_color/effect.toml)

<a id="frame_repair"></a>

### MRD Frame Repair

Repairs a clip two ways. Mode Damage Matte repairs damage — dropouts, dust, scratches, burned-in marks — marked white in the Damage Matte layer by filling those pixels from neighbouring frames: the average of the frames Reach frames before and after (Both), or just the previous or the next one; greys blend partially. It works where the damaged spot moves or flickers from frame to frame; damage that stays put needs a spatial fix. Mode Replace Frames replaces whole frames — Repair Frames frames starting at Repair Frame (a frame number, e.g. a dropped or corrupted run) — with a time-warped version of the frames around them: the picture is interpolated between the last good frame before the run and the first one after it, each in-between frame at its own moment. Motion Compensated (the default) first finds how the picture moved between those two frames (a block-matching motion field: every Block Size pixels matched within Search Range pixels, as MRD Retime) and slides both along it, so motion stays crisp instead of cross-fading; with it off the frames are plainly blended.

`MRD_FrameRepair` · [manifest](../effects/frame_repair/effect.toml)

<a id="grunge"></a>

### MRD Grunge

Dirties the picture with up to four kinds of grunge: blotchy Stains (tinted by Stain Color), low-frequency Grime that darkens, small Flecks of dirt and hair, and vertical Scratches. Each has its own amount and size (full-resolution pixels); Detail sets the noise octaves and Seed picks another pattern.

`MRD_Grunge` · [manifest](../effects/grunge/effect.toml)

<a id="scanlines"></a>

### MRD Scanlines

Overlays the horizontal scan lines and color phosphor stripes of a TV or CRT monitor. Line Spacing is in full-resolution pixels; Darkness sets how dark the gaps get; Phosphor adds the red-green-blue column pattern; Noise adds grain that changes every frame when animated.

`MRD_Scanlines` · [manifest](../effects/scanlines/effect.toml)

<a id="scanlines_mono"></a>

### MRD Scanlines Mono

Turns the picture into a black-and-white monitor image with horizontal scan lines. Line Spacing is in full-resolution pixels; Darkness sets how dark the gaps get; Noise adds grain that changes every frame when animated.

`MRD_ScanlinesMono` · [manifest](../effects/scanlines_mono/effect.toml)

<a id="sensor_grain"></a>

### MRD Sensor Grain

High-fidelity digital-camera grain: separate red, green and blue grain fields (each with its own Size and Amount relative to the overall Size and Amount), blended from a shared luminance grain by Chroma, with Clumping mixing in coarser grain. The grain follows the picture: Shadows, Midtones and Highlights set its strength across the tones, and Shot Noise makes it grow with the square root of the brightness like real sensor noise. Changes every frame unless Animate is off. Sizes are in full-resolution pixels.

`MRD_SensorGrain` · [manifest](../effects/sensor_grain/effect.toml)

<a id="three_strip"></a>

### MRD Three-Strip Color

Recreates the saturated look of classic three-strip dye-transfer film: each color record is printed with its own dye, pushing the primaries apart. Separation sets how strongly the colors separate.

`MRD_ThreeStrip` · [manifest](../effects/three_strip/effect.toml)

<a id="two_strip"></a>

### MRD Two-Strip Color

Recreates early two-color film, which recorded only red and green: reds and greens survive, true blues are lost, and a little synthetic blue comes from the dyes. Blue Fringe sets how much of that dye blue appears.

`MRD_TwoStrip` · [manifest](../effects/two_strip/effect.toml)

<a id="vignette"></a>

### MRD Vignette

Darkens the frame toward its corners with a falloff fitted to the layer. Amount sets the maximum darkening, Size positions the falloff relative to the frame (100% reaches the corners), and Feather widens the transition. Roundness reshapes the falloff: positive values move toward a perfect circle, negative values hug the frame like a rounded rectangle. Alpha is untouched.

`MRD_Vignette` · [manifest](../effects/vignette/effect.toml)


## Time

<a id="channel_time"></a>

### MRD Channel Time

Takes the red, green and blue channels from different moments — Red Offset, Green Offset and Blue Offset frames from the current one — so anything moving splits into color fringes while still areas stay intact.

`MRD_ChannelTime` · [manifest](../effects/channel_time/effect.toml)

<a id="diffuse_echo"></a>

### MRD Diffuse Echo

Echo trails that scatter: like MRD Echo, but each echo is thrown off by a random offset that grows with its age (Spread, full-resolution pixels per echo), so the trail diffuses into a cloud of ghosts. Deterministic from Seed.

`MRD_DiffuseEcho` · [manifest](../effects/diffuse_echo/effect.toml)

<a id="echo"></a>

### MRD Echo

Trails the layer with Echoes copies of itself from other frames, Echo Frames apart (negative = earlier frames, positive = later). The current frame shows at Starting Intensity and each echo is Decay times fainter than the one before. Operator: Add, Screen, Maximum, Behind (echoes stacked behind the current frame) or Average.

`MRD_Echo` · [manifest](../effects/echo/effect.toml)

<a id="edit_glitch"></a>

### MRD Edit Glitch

Shuffles the edit: the clip is cut into Segment Length pieces. Jump Cuts: with Probability percent, a piece is replaced by another one up to Shuffle Range pieces earlier or later (playing from the same point within it) — seeded random jump cuts. Shuffle Whole Clip re-edits the entire clip: every piece is used exactly once, in a random but repeatable order (Probability and Shuffle Range don't apply); Clip Length (frames) sets how much of the layer is cut up, 0 = its whole duration. Seed picks another order.

`MRD_EditGlitch` · [manifest](../effects/edit_glitch/effect.toml)

<a id="feedback"></a>

### MRD Feedback

Video feedback: echoes of earlier frames, each one zoomed (Zoom per echo), turned (Rotate per echo) and shifted (Drift per echo, full-resolution pixels) once more than the last around Center, screened over the current frame (or stacked behind it — visible where the layer is transparent — or added) — tunnels, spirals and trails. Starting Intensity and Decay set the echo strengths. Distortion also bends each echo further than the last: Bubble swells it around Center like a bubble (Bubble sets how strongly, Bubble Size how wide, in percent of the layer's half height) — the catalog's Feedback Bubble; Lens displaces it along the gradient of the Lens Layer's brightness, so the echoes slide off its slopes (Lens Amount) — the catalog's Feedback Distort. Each echo is built from the layer's earlier frames, not from the previous output, so scrubbing never needs earlier renders.

`MRD_Feedback` · [manifest](../effects/feedback/effect.toml)

<a id="frame_grab"></a>

### MRD Frame Grab

Shows the layer's frame number Grab Frame, whatever the current time: a still while Grab Frame stays put. Animate Grab Frame to retime the clip any way you like — keyframe it to speed up, slow down, hold or reverse the footage (Get Frame): at output frame t you see source frame Grab Frame(t), rounded to a whole frame.

`MRD_FrameGrab` · [manifest](../effects/frame_grab/effect.toml)

<a id="frame_jitter"></a>

### MRD Frame Jitter

Makes playback stutter: every Hold frames, with Probability percent, the layer jumps to a random frame up to Range frames earlier or later and holds it for the beat; otherwise it plays normally. Deterministic from Seed.

`MRD_FrameJitter` · [manifest](../effects/frame_jitter/effect.toml)

<a id="freeze_frame"></a>

### MRD Freeze Frame

Freezes motion. Mode Every N Frames holds each group of Freeze Frames frames on its first frame — with Freeze Frames 5 and the clip's frames 1 2 3 4 5 6 7 8 9 10 11, the output is 1 1 1 1 1 6 6 6 6 6 11 — for a stuttering, low-frame-rate look. Mode At Frame freezes on frame Freeze At (a frame number): Hold After shows that frame from it onward, Hold Before shows it up to it; the rest of the clip plays normally.

`MRD_FreezeFrame` · [manifest](../effects/freeze_frame/effect.toml)

<a id="motion_detect"></a>

### MRD Motion Detect

Finds what moved: compares each pixel's brightness with the same pixel in the Compare With frame and marks the difference above Threshold (with Softness). Output: the motion Matte, the layer with moving areas tinted Highlight Color, or only the moving areas kept (alpha).

`MRD_MotionDetect` · [manifest](../effects/motion_detect/effect.toml)

<a id="nearest_color"></a>

### MRD Nearest Color

Collects, per pixel, the color closest to Match Color across Frames consecutive frames (trailing, centered or leading the current one): pick the background color as Match Color and moving foreground objects drop out, leaving a clean plate; pick a subject color to keep it wherever it passes. Transparent frames never win.

`MRD_NearestColor` · [manifest](../effects/nearest_color/effect.toml)

<a id="retime"></a>

### MRD Retime

Plays the layer at Speed percent (negative plays backwards) around Anchor Frame, where retimed and real time meet. Frame Blend builds the in-between times from the two nearest source frames; off, it picks the nearest one. Motion Compensated (with Frame Blend on) first finds how the picture moved between those two frames — a block-matching motion field: every Block Size pixels of the picture is matched within Search Range pixels, the vectors are median-smoothed and interpolated across blocks — and slides each frame along it to the in-between moment before blending, so motion stays crisp and smooth in slow motion instead of ghosting as two overlapped copies. It cannot invent what a motion uncovers, flat areas carry no motion of their own (they take their neighbors' vectors) and motion beyond Search Range falls back toward a plain blend. (Block matching, not dense optical flow.)

`MRD_Retime` · [manifest](../effects/retime/effect.toml)

<a id="reverse"></a>

### MRD Reverse

Plays the clip backwards. Frame Range plays the stretch from Start Frame to End Frame backwards (the rest of the clip is untouched). Each Edit cuts the clip into pieces Edit Length frames long and plays each piece backwards in place (1 2 3 4 5 6 7 8 9 10 becomes 5 4 3 2 1 10 9 8 7 6 at length 5). Whole Clip plays the entire clip from its last frame to its first; Clip Length (frames) sets how long the clip is, 0 = the layer's duration.

`MRD_Reverse` · [manifest](../effects/reverse/effect.toml)

<a id="shake"></a>

### MRD Shake

A procedural camera shake: the layer wobbles by up to Amplitude X / Y (full-resolution pixels), Rotation and Zoom, following smooth random motion Frequency times per second with Detail layers of finer jitter — deterministic from Seed, so it renders the same every time. Hide Edges scales the layer up just enough to keep the frame edges out of view; otherwise Edges fills what is revealed.

`MRD_Shake` · [manifest](../effects/shake/effect.toml)

<a id="stabilize"></a>

### MRD Stabilize

Steadies a shaky shot by block matching (no optical flow). For each of the Smoothing frames around the current one (or only earlier ones, Window: Past Only) the shot's shift is found by matching the brightness of a grid of points (Accuracy) within Search Range full-resolution pixels, to a fraction of a pixel with Subpixel on; the current frame then moves onto the weighted average of those positions. Steady pans and slow drifts stay; jitter goes. Motion: Position, Rotation & Scale also matches each quarter of the frame on its own and fits the small turn and zoom (up to a few degrees / percent per frame) that best explains how the quarters moved; a quarter with little texture counts less, and a turn the quarters don't agree on (something moving in the shot) or that is within matching noise is left alone. Correction scales the move, Max Correction limits the shift; Zoom enlarges the frame to hide the edges the move reveals (or Edges: Hold repeats them). Motion Source: Live (the default) re-measures the neighbor frames at every render. Analyzed uses the motion stored by the Analyze button, which walks the layer once (it checks out every frame of the layer's own duration, at full resolution, as it reaches this effect; the composition must be at Full resolution; the comp's work area is not available to an effect while a button is pressed, so the whole layer is analyzed, at most 16384 frames - a longer layer is analyzed around the current frame). Each frame is matched against the 8 frames before it, so far neighbors are measured directly like Live does, and the whole path is solved once, weighing every measurement by how reliable it is (flat, noisy or low-contrast stretches count little and follow the line between the frames that could be measured; nothing is simply held), which beats Live on noisy and low-contrast footage. The status line says what was found, including how many frames could not be measured reliably (weak). The analysis is stored in the project (24 bytes a frame; an empty one 64 bytes) as a parameter, so Undo / Redo, copy / paste and saving work, and every render reads exactly what the Effect Controls show. Analyze also switches Motion Source to Analyzed. Scrubbing and playback then cost no matching, and the result no longer depends on which frames After Effects happens to have cached or in which order they render. Smoothing, Window, Correction, Max Correction, Zoom and Edges still apply to the stored motion, so they can be changed without analyzing again. Changing Search Range, Accuracy, Subpixel or (from Position to Position, Rotation & Scale) Motion, or the layer's size or frame rate, makes the analysis out of date; a frame that is not covered by it (outside the analyzed range, near the end of a partial range, or while the analysis is out of date) renders Live, as the status line says. Every frame is also compared with a small signature of what was analyzed: a frame that no longer matches (the effect pasted onto other footage, the footage swapped) is matched Live instead of being given the old path. A black, flat or cut frame is carried between the frames that could be measured. Reset Analysis clears it. An analysis is of the layer as it reaches this effect: analyze again after changing anything above Stabilize.

`MRD_Stabilize` · [manifest](../effects/stabilize/effect.toml)

<a id="time_average"></a>

### MRD Time Average

Averages Frames consecutive frames of the layer — trailing behind the current frame, centered on it or leading it — with Box (equal) or Triangle (the current frame weighted most) weighting: smooths noise and flicker in still areas and turns motion into a blur.

`MRD_TimeAverage` · [manifest](../effects/time_average/effect.toml)

<a id="time_displacement"></a>

### MRD Time Displacement

Shifts each pixel in time by the brightness of the Time Map layer: white pixels show the frame Max Displacement frames away (negative = earlier), black ones the current frame, greys in between (neighbouring frames blended). Invert Map swaps the ends.

`MRD_TimeDisplacement` · [manifest](../effects/time_displacement/effect.toml)

<a id="time_slice"></a>

### MRD Time Slice

A slit-scan: each row of the layer shows a different moment — the top row the current frame and each row further down up to Max Delay frames earlier (Bottom to Top reverses it), neighbouring frames blended so moving things stretch and bend.

`MRD_TimeSlice` · [manifest](../effects/time_slice/effect.toml)


## Transitions

<a id="wipe_blob"></a>

### MRD Blob Wipe

Reveals the Transition To layer through big smooth-edged blobs that grow and merge as Progress moves from 0 to 100%. Scale sets the blob size in full-resolution pixels, Detail roughens the outlines, Distort bends them, Seed reshuffles the shapes, Softness feathers the front, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipeBlob` · [manifest](../effects/wipe_blob/effect.toml)

<a id="wipe_bubble"></a>

### MRD Bubble Wipe

Reveals the Transition To layer through bubbles that grow from scattered points and merge as Progress moves from 0 to 100%. Cell Size sets the bubble spacing in full-resolution pixels, Bubble Shape picks Round, Square, or Diamond bubbles, Seed reshuffles the points, Softness feathers the bubble edges, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipeBubble` · [manifest](../effects/wipe_bubble/effect.toml)

<a id="card_flip"></a>

### MRD Card Flip

Transitions to the Transition To layer by spinning and sliding the outgoing layer away like a card to reveal the incoming layer behind it: over the transition the card turns Revolutions times around Center, flips (Flip, around the vertical axis) and tilts in 3-D under a camera Camera Distance away (full-resolution pixels), scales to End Scale and slides by Shift X / Shift Y (percent of the frame). Motion Blur (percent of the transition covered by the shutter) smears the move; Easing shapes its speed. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_CardFlip` · [manifest](../effects/card_flip/effect.toml)

<a id="wipe_cellular"></a>

### MRD Cellular Wipe

Reveals the Transition To layer through organic cells as Progress moves from 0 to 100%: cell interiors open first and the cell walls dissolve last. Cell Size sets the cell spacing in full-resolution pixels, Seed reshuffles the pattern, Softness feathers the walls, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipeCellular` · [manifest](../effects/wipe_cellular/effect.toml)

<a id="tv_channel_change"></a>

### MRD Channel Surf

Switches to the Transition To layer like changing the channel on an old television: as Progress runs from 0 to 100%, the outgoing picture loses its reception — it rolls, wobbles, splits into red and blue, loses color and drowns in snow, bars and scanlines — and fades to black at the halfway point; then the new channel appears through the same bad reception, which clears until only the clean incoming layer is left. Roll is how far the picture rolls at the worst point (percent of the frame height) and Roll Speed keeps it rolling (full-resolution pixels per second); the other controls set each artifact's strength at the worst point. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ChannelSurf` · [manifest](../effects/tv_channel_change/effect.toml)

<a id="wipe_checker"></a>

### MRD Checker Wipe

Reveals the Transition To layer in a checkerboard: alternating cells bloom in two phases as Progress moves from 0 to 100%. Cell Size is in full-resolution pixels, Cell Fill picks how each cell changes over (Box Bloom, Round Bloom, or Solid, which switches the whole cell at its phase), Softness feathers the cell edges, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipeChecker` · [manifest](../effects/wipe_checker/effect.toml)

<a id="wipe_circle"></a>

### MRD Circle Wipe

Reveals the Transition To layer inside a growing circle as Progress moves from 0 to 100%. Center places the circle, Softness feathers its edge, and Invert shrinks the circle around this layer instead. With no layer connected, the wipe reveals transparency. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed.

`MRD_WipeCircle` · [manifest](../effects/wipe_circle/effect.toml)

<a id="wipe_clock"></a>

### MRD Clock Wipe

Sweeps around Center like a clock hand, revealing the Transition To layer as Progress moves from 0 to 100%. Start Angle sets where the sweep begins (0 degrees is straight up), Softness feathers the sweeping edge, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed.

`MRD_WipeClock` · [manifest](../effects/wipe_clock/effect.toml)

<a id="wipe_cloud"></a>

### MRD Cloud Wipe

Reveals the Transition To layer through large, billowy cloud shapes as Progress moves from 0 to 100%. Scale sets the cloud size in full-resolution pixels, Detail adds wispy edges, Distort churns the billows, Seed reshuffles the sky, Softness feathers the front, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipeCloud` · [manifest](../effects/wipe_cloud/effect.toml)

<a id="cut_to_dissolve"></a>

### MRD Cut To Dissolve

Turns a hard cut inside one clip into a dissolve, with no handles needed: set Cut Frame to the first frame of the new shot; for Duration frames around it the last frame of the old shot and the first frame of the new one (each held still) are cross-faded with the moving footage on the other side of the cut.

`MRD_CutToDissolve` · [manifest](../effects/cut_to_dissolve/effect.toml)

<a id="diffuse_dissolve"></a>

### MRD Diffuse Dissolve

Dissolves to the Transition To layer by scrambling pixels: the outgoing layer scatters apart while the incoming one gathers into place. Amount is the largest scatter distance in full-resolution pixels; Scatter Width and Height stretch it horizontally or vertically. Animate re-scrambles every frame for a boiling look. 0% and 100% are exact copies of the two layers.

`MRD_DiffuseDissolve` · [manifest](../effects/diffuse_dissolve/effect.toml)

<a id="wipe_diffuse"></a>

### MRD Diffuse Wipe

Dissolves to the Transition To layer through per-pixel noise as Progress moves from 0 to 100% — the classic speckle dissolve. Seed changes the pattern, Softness turns the hard speckle into a smoother grain fade, and Invert reverses which side is revealed. The pattern is locked to the frame, so it does not crawl. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipeDiffuse` · [manifest](../effects/wipe_diffuse/effect.toml)

<a id="dissolve"></a>

### MRD Dissolve

Crossfades from this layer to the Transition To layer as Progress moves from 0 to 100%. With no layer connected, the image dissolves to transparent. The template for the whole dissolve family.

`MRD_Dissolve` · [manifest](../effects/dissolve/effect.toml)

<a id="wipe_dots"></a>

### MRD Dots Wipe

Reveals the Transition To layer through a grid of growing dots that merge to cover the frame as Progress moves from 0 to 100%. Cell Size sets the dot spacing in full-resolution pixels, Softness feathers the dot edges, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipeDots` · [manifest](../effects/wipe_dots/effect.toml)

<a id="wipe_wedge2"></a>

### MRD Double Wedge Wipe

Opens two opposing wedges around Center, spreading from the Start Angle axis until they fill the frame as Progress moves from 0 to 100%. Softness feathers the wedge edges and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed.

`MRD_WipeWedge2` · [manifest](../effects/wipe_wedge2/effect.toml)

<a id="film_dissolve"></a>

### MRD Film Dissolve

Crossfades to the Transition To layer like a film (optical) dissolve: the two pictures are mixed in linear light — decoded by Gamma, mixed, re-encoded — so highlights hold on longer and the midpoint looks brighter and richer than a plain dissolve, which dips toward the average. Gamma 1 is an ordinary dissolve; higher values keep the highlights longer. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_FilmDissolve` · [manifest](../effects/film_dissolve/effect.toml)

<a id="film_roll"></a>

### MRD Film Roll

Changes to the Transition To layer like film slipping in a projector gate: as Progress runs from 0 to 100%, this layer rolls up and off the frame while the next one rolls on from below, the two separated by a Frame Line (full-resolution pixels, in Line Color). Ease In/Out starts and stops the roll smoothly. While it rolls the film is damaged — the frame Shakes, Flickers, and picks up Scratches, Dust, hairs and Stains — most strongly mid-roll; Damage scales all of it. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_FilmRoll` · [manifest](../effects/film_roll/effect.toml)

<a id="flutter_cut"></a>

### MRD Flutter Cut

Transitions to the Transition To layer by cutting rapidly back and forth: the transition is split into Cuts beats, and in each the incoming layer holds for a growing share, so the cutting flutters from mostly outgoing to mostly incoming. Cut Change makes the beats get longer (positive) or shorter (negative) as the transition runs. Flash Frames replaces that percentage of incoming beats with a solid Flash Color frame or an inverted frame (Flash Type), picked by Seed. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_FlutterCut` · [manifest](../effects/flutter_cut/effect.toml)

<a id="wipe_flux"></a>

### MRD Flux Wipe

Reveals the Transition To layer through a churning, flowing noise front as Progress moves from 0 to 100%. Scale sets the pattern size in full-resolution pixels, Detail adds finer octaves, Distort sets how strongly the pattern folds and flows, Seed reshuffles it, Softness feathers the front, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipeFlux` · [manifest](../effects/wipe_flux/effect.toml)

<a id="wipe_wedge4"></a>

### MRD Four Wedge Wipe

Opens four wedges around Center, spreading from the Start Angle directions until they fill the frame as Progress moves from 0 to 100%. Softness feathers the wedge edges and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed.

`MRD_WipeWedge4` · [manifest](../effects/wipe_wedge4/effect.toml)

<a id="wipe_line"></a>

### MRD Line Wipe

Sweeps a straight edge across the frame, revealing the Transition To layer as Progress moves from 0 to 100%. Angle sets the travel direction (0 degrees wipes downward, 90 wipes left to right), Softness feathers the edge, and Invert reverses which side is revealed. With no layer connected, the wipe reveals transparency. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed.

`MRD_WipeLine` · [manifest](../effects/wipe_line/effect.toml)

<a id="luma_dissolve"></a>

### MRD Luma Dissolve

Dissolves to the Transition To layer in the order of the images' own brightness, so one picture seems to emerge through the other. Luma Source picks whose brightness drives the order (the outgoing layer, the incoming one, or both); Order chooses whether dark or bright areas change first; Softness widens the blend between them. 0% and 100% are exact copies of the two layers.

`MRD_LumaDissolve` · [manifest](../effects/luma_dissolve/effect.toml)

<a id="wipe_moire"></a>

### MRD Moire Wipe

Reveals the Transition To layer through a moire interference lattice: two ring patterns around slightly separated centers beat against each other, and the interference patches open up as Progress moves from 0 to 100%. Center places the pattern, Separation Angle and Separation set the offset between the two ring centers (as a percentage of the frame), Frequency sets the ring density, Softness feathers the patches, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipeMoire` · [manifest](../effects/wipe_moire/effect.toml)

<a id="parallax_strips_transition"></a>

### MRD Parallax Strips Transition

Transitions to the Transition To layer through glass strips: strips running along Direction break up the picture in three depth layers — nearer layers wider and faster — each strip showing the image shifted along it (Shift, full-resolution pixels) and bent across it like a lens (Refraction), with a bright rim (Highlight) — carry the incoming layer in over the outgoing one. The strips open one after another (Stagger) until they cover the frame, while their shift, bend and rim ease away, so the incoming layer settles cleanly; the layers drift Drift Travel across over the transition (plus Drift Speed per second). Strip Size sets the spacing. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ParallaxStripsTransition` · [manifest](../effects/parallax_strips_transition/effect.toml)

<a id="wipe_plasma"></a>

### MRD Plasma Wipe

Reveals the Transition To layer through smooth fractal-noise blobs as Progress moves from 0 to 100%. Scale sets the pattern size in full-resolution pixels, Detail adds finer octaves, Distort warps the pattern for a churning look, Seed reshuffles it, Softness feathers the front, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipePlasma` · [manifest](../effects/wipe_plasma/effect.toml)

<a id="wipe_pointillize"></a>

### MRD Pointillize Wipe

Reveals the Transition To layer through points that fill the frame as Progress moves from 0 to 100%. Cell Size sets the point spacing in full-resolution pixels. Animation picks how they arrive: Grow In Order (staggered growth, the classic look), Pop In Order (each cell switches whole at its turn), or Grow Together (all points grow in unison). Point Shape chooses Round, Square, or Diamond points. Seed reshuffles the order, Softness feathers the edges, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipePointillize` · [manifest](../effects/wipe_pointillize/effect.toml)

<a id="wipe_rect"></a>

### MRD Rectangle Wipe

Reveals the Transition To layer inside a growing rectangle centered on Center as Progress moves from 0 to 100%. Softness feathers the edges and Invert shrinks the rectangle around this layer instead. With no layer connected, the wipe reveals transparency. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed.

`MRD_WipeRect` · [manifest](../effects/wipe_rect/effect.toml)

<a id="wipe_rings"></a>

### MRD Rings Wipe

Reveals the Transition To layer in concentric rings around Center as Progress moves from 0 to 100%. Rings sets how many bands sweep simultaneously, Softness feathers their edges, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipeRings` · [manifest](../effects/wipe_rings/effect.toml)

<a id="wipe_star"></a>

### MRD Star Wipe

Reveals the Transition To layer inside a growing star centered on Center as Progress moves from 0 to 100%. Points sets the number of spikes, Pointiness their depth, Spike Sharpness how thin the rays taper (1 is the classic rounded star, higher is spikier), and Rotation their orientation. Softness feathers the edges and Invert shrinks the star around this layer instead. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed.

`MRD_WipeStar` · [manifest](../effects/wipe_star/effect.toml)

<a id="static_dissolve"></a>

### MRD Static Dissolve

Dissolves to the Transition To layer through random noise: Pixel Static switches blocks of Speckle Size pixels in random order, Speckle uses soft noise blobs. Static Amount mixes flickering TV static over the picture, strongest at the halfway point. Animate Static makes the static change every frame; Shimmer Pattern re-randomizes the dissolve order every frame for a boiling look. Sizes are in full-resolution pixels.

`MRD_StaticDissolve` · [manifest](../effects/static_dissolve/effect.toml)

<a id="strip_slide"></a>

### MRD Strip Slide

Animate Completion from 0 to 100%: breaks the layer into strips (Strip Width, full-resolution pixels, across Direction) and slides them off the frame along Direction one after another — Order picks which go first, Slide which way each goes, Stagger how spread out their starts are — smeared by Motion Blur (percent of the transition covered by the shutter), revealing the Background layer (transparent when none is chosen).

`MRD_StripSlide` · [manifest](../effects/strip_slide/effect.toml)

<a id="strip_slide_transition"></a>

### MRD Strip Slide Transition

Transitions to the Transition To layer: breaks the layer into strips (Strip Width, full-resolution pixels, across Direction) and slides them off the frame along Direction one after another — Order picks which go first, Slide which way each goes, Stagger how spread out their starts are — smeared by Motion Blur (percent of the transition covered by the shutter), revealing the incoming layer behind. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_StripSlideTransition` · [manifest](../effects/strip_slide_transition/effect.toml)

<a id="wipe_stripes"></a>

### MRD Stripes Wipe

Reveals the Transition To layer in parallel bars as Progress moves from 0 to 100%. Angle sets the bars' travel direction, Stripes sets how many sweep at once, Softness feathers their edges, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipeStripes` · [manifest](../effects/wipe_stripes/effect.toml)

<a id="swish_pan"></a>

### MRD Swish Pan

Transitions to the Transition To layer like a fast camera pan: the outgoing layer slides off the frame in Direction while the incoming layer slides on behind it (Gap, percent of the frame, separates them), smeared by Motion Blur (percent of the transition covered by the shutter). Whip easing puts most of the move in the middle of the transition. Works best on short transitions. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_SwishPan` · [manifest](../effects/swish_pan/effect.toml)

<a id="through_auto_paint"></a>

### MRD Through Auto Paint

Dissolves to the Transition To layer through a painting: the outgoing layer turns into brush strokes that grow broader and simpler — down to a few big strokes of color — as Progress nears 50%, crossfades there into a painting of the incoming layer, which then grows finer and more detailed until the clean layer fades in. Peak Brush Size, Stroke Length and Stroke Width are the strokes at the halfway point (full-resolution pixels); the other controls are as in MRD Auto Paint. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughAutoPaint` · [manifest](../effects/through_auto_paint/effect.toml)

<a id="through_blur"></a>

### MRD Through Blur

Cross-dissolves to the Transition To layer through a blur: both sides blur up to Peak Blur at the halfway point and sharpen back out as Progress moves from 0 to 100%. Frames at 0% and 100% are exact copies of the outgoing and incoming layers. Peak Blur is in full-resolution pixels.

`MRD_ThroughBlur` · [manifest](../effects/through_blur/effect.toml)

<a id="through_bubble"></a>

### MRD Through Bubble

Cross-dissolves to the Transition To layer through a bubble warp: the outgoing layer is warped away by a field of bulging bubbles while it fades out, and the incoming layer is unwarped into place as it fades in, the warp swelling to Peak Amplitude (full-resolution pixels) at the halfway point. Size and Detail shape the bubbles, Shift Speed drifts them and Seed picks another field, as in MRD Bubble Warp. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughBubble` · [manifest](../effects/through_bubble/effect.toml)

<a id="through_edge_rays"></a>

### MRD Through Contour Rays

Cross-dissolves to the Transition To layer through beams of light cast from the edges of both sides, radiating from Center and peaking at Peak Intensity halfway through. Edge Gain and Edge Threshold pick the edges; Tint colors the light. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughContourRays` · [manifest](../effects/through_edge_rays/effect.toml)

<a id="through_pixel_mosh"></a>

### MRD Through Datamosh

Cross-dissolves to the Transition To layer through a datamosh glitch: blocks of both layers pull and smear their picture along a flowing motion field, the share of corrupted blocks and the size of the moves peaking (Peak Corruption) at the halfway point and clearing toward the ends. Sizes are in full-resolution pixels. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughDatamosh` · [manifest](../effects/through_pixel_mosh/effect.toml)

<a id="through_defocus"></a>

### MRD Through Defocus

Cross-dissolves to the Transition To layer through a lens defocus: both sides blur into iris-shaped bokeh that grows to Peak Radius (full-resolution pixels, at most 63 render pixels) at the halfway point and sharpens again toward the ends. Iris Points, Roundness and Iris Rotation shape the bokeh; Highlight Boost makes bright spots bloom. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughDefocus` · [manifest](../effects/through_defocus/effect.toml)

<a id="through_digital_damage"></a>

### MRD Through Digital Damage

Cross-dissolves to the Transition To layer through a burst of digital stream corruption: blocks break (shifted, pixelized, false-colored, noise) and strips tear, the Density and Tear Probability rising to their peak at the halfway point and clearing toward the ends as Progress moves from 0 to 100%. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughDigitalDamage` · [manifest](../effects/through_digital_damage/effect.toml)

<a id="through_distort"></a>

### MRD Through Distort

Cross-dissolves to the Transition To layer through a liquid noise distortion: both sides warp by a smooth fractal displacement field up to Peak Amplitude (full-resolution pixels) at the halfway point, easing back to sharp as Progress moves from 0 to 100%. The field drifts Drift X/Y pixels over the transition (plus Shift Speed per second); Size and Detail shape it, Seed picks a new one. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughDistort` · [manifest](../effects/through_distort/effect.toml)

<a id="through_energy_zap"></a>

### MRD Through Energy Zap

Cross-dissolves to the Transition To layer through a burst of lightning: Bolts shoot from Source toward Target during the first half of the transition and drain away behind their tips in the second, crackling (Amplitude, Detail Size, Detail, Jaggedness, Branches, Wiggle Speed) with their ends spread by Vary Endpoint; the glow and core swell to their Peak intensities at the halfway point. Sizes are in full-resolution pixels. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughEnergyZap` · [manifest](../effects/through_energy_zap/effect.toml)

<a id="through_film_burn"></a>

### MRD Through Film Burn

Cross-dissolves to the Transition To layer through a film burn: warm light bleeds in from the frame edge(s) (Sides) and floods up to Peak Bleed Width (percent of the frame) and Peak Intensity at the halfway point, the sprocket margin slides in (Sprocket Margin, full-resolution pixels), and dust specks and grain flicker every frame, all clearing toward the ends. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughFilmBurn` · [manifest](../effects/through_film_burn/effect.toml)

<a id="through_film_look"></a>

### MRD Through Film Look

Cross-dissolves to the Transition To layer through a film look that swells to its full Peak Strength at the halfway point: soft focus and halation, the film grade, a vignette and grain, plus an exposure Flash (stops) at the midpoint. The grade controls are those of MRD Film Look. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughFilmLook` · [manifest](../effects/through_film_look/effect.toml)

<a id="through_flashbulbs"></a>

### MRD Through Flashbulbs

Cross-dissolves to the Transition To layer through a barrage of paparazzi flashbulbs: flashes pop at random places (Rate per second, decaying over Duration) and lift the whole frame's exposure, their Peak Strength and Pop swelling to the halfway point and dying away toward the ends. Deterministic from Seed and the time. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughFlashbulbs` · [manifest](../effects/through_flashbulbs/effect.toml)

<a id="through_glare"></a>

### MRD Through Glare

Cross-dissolves to the Transition To layer through a lens glare: star streaks and a dispersed rainbow halo flare from the brightest parts of both sides, peaking halfway through the transition. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughGlare` · [manifest](../effects/through_glare/effect.toml)

<a id="through_glint"></a>

### MRD Through Glint

Cross-dissolves to the Transition To layer through star glints: bright spots on both sides flare into Points-ray stars that grow to Peak Length (full-resolution pixels) and Peak Intensity at the halfway point, then shrink away. Frames at 0% and 100% are exact copies of the outgoing and incoming layers. Colors: Tint colors every glint; Rainbow runs each streak through the hues instead (Color Cycles rainbows per streak, Shift Out slides them outward), as in MRD Rainbow Glint.

`MRD_ThroughGlint` · [manifest](../effects/through_glint/effect.toml)

<a id="through_glow"></a>

### MRD Through Glow

Cross-dissolves to the Transition To layer through a glow bloom: both sides glow up to Peak Intensity at the halfway point and settle back as Progress moves from 0 to 100%. Frames at 0% and 100% are exact copies of the outgoing and incoming layers. Threshold sets which highlights bloom, Width the bloom size in full-resolution pixels, and Blend the Add/Screen compositing.

`MRD_ThroughGlow` · [manifest](../effects/through_glow/effect.toml)

<a id="through_hifi_glow"></a>

### MRD Through Hi-Fi Glow

Cross-dissolves to the Transition To layer through a rich multi-scale glow: both sides bloom up to Peak Intensity at the halfway point and settle back as Progress moves from 0 to 100%. Threshold and Knee pick the light sources; Width is the first glow layer's size (full-resolution pixels), each further layer Layer Spread times wider and weighted by Falloff; Tint colors the light. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughHiFiGlow` · [manifest](../effects/through_hifi_glow/effect.toml)

<a id="through_lens_flare"></a>

### MRD Through Lens Flare

Cross-dissolves to the Transition To layer behind a lens flare that sweeps from Light Start to Light End as Progress runs, peaking at Peak Brightness at the halfway point: glow and hot core, anamorphic streak, star rays, a dispersed halo and a trail of ghosts through Flare Center. Sizes follow Scale (percent of a tenth of the frame diagonal). Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughLensFlare` · [manifest](../effects/through_lens_flare/effect.toml)

<a id="through_light_leak"></a>

### MRD Through Light Leak

Cross-dissolves to the Transition To layer through a film light leak: warm blobs of light flood in from the frame edges, wandering and breathing as the clip plays, swelling to Peak Intensity halfway through and clearing toward the ends. Organic breaks the light up; Blend screens (never clips) or adds it. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughLightLeak` · [manifest](../effects/through_light_leak/effect.toml)

<a id="through_pixel_sort"></a>

### MRD Through Pixel Sort

Cross-dissolves to the Transition To layer through a pixel sort: runs of pixels along the lines are sorted by the Sort By value, the sorted range widening from Threshold High down to Threshold Low and the stretches growing to Peak Span (full-resolution pixels, up to 64 at render size) at the halfway point, then settling back toward the ends. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughPixelSort` · [manifest](../effects/through_pixel_sort/effect.toml)

<a id="through_puddle"></a>

### MRD Through Puddle

Cross-dissolves to the Transition To layer through concentric puddle ripples around Center: the ripples swell to Peak Amplitude (full-resolution pixels) at the halfway point and calm as Progress moves from 0 to 100%, travelling Phase Travel outward over the transition. Inner/Outer Radius and Softness confine the ripples to a ring. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughPuddle` · [manifest](../effects/through_puddle/effect.toml)

<a id="through_rays"></a>

### MRD Through Rays

Cross-dissolves to the Transition To layer through bursts of light rays: beams stream from the bright parts of both sides away from Center, peaking at Peak Intensity halfway and fading toward the ends as Progress moves from 0 to 100%. Threshold picks the emitting areas; Ray Length, Falloff and Samples shape the beams. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughRays` · [manifest](../effects/through_rays/effect.toml)

<a id="through_shake"></a>

### MRD Through Shake

Cross-dissolves to the Transition To layer through a camera shake: both sides jolt by random offsets, rotations and zooms up to Peak Shake (full-resolution pixels), Peak Rotation and Peak Zoom at the halfway point, calming toward the ends. Shake Rate sets how many new jolts per second; Seed picks a different shake. Mirror edges hide the frame border. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughShake` · [manifest](../effects/through_shake/effect.toml)

<a id="through_vortex"></a>

### MRD Through Vortex

Cross-dissolves to the Transition To layer through a whirlpool: the outgoing layer twists away around Center — up to Peak Twist at the halfway point, easing to none at Radius (full-resolution pixels) — and the incoming layer untwists into place. Peak Spin also rotates the whole frame at the midpoint; Twist Speed keeps the vortex turning over time. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughVortex` · [manifest](../effects/through_vortex/effect.toml)

<a id="through_waves"></a>

### MRD Through Waves

Cross-dissolves to the Transition To layer through a wave distortion: both sides ripple up to Peak Amplitude (full-resolution pixels) at the halfway point and settle back as Progress moves from 0 to 100%. The waves travel Phase Travel over the transition (plus Phase Speed per second); Direction, Wavelength and Wave Type shape them. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_ThroughWaves` · [manifest](../effects/through_waves/effect.toml)

<a id="tile_scatter"></a>

### MRD Tile Scatter

Breaks the picture into tiles that fly apart while the Transition To layer's tiles fly in and settle into place. Tile Size is in full-resolution pixels, Spread is how far tiles travel (in tiles), and Shrink makes flying tiles smaller. Seed changes every tile's direction and speed. 0% and 100% are exact copies of the two layers.

`MRD_TileScatter` · [manifest](../effects/tile_scatter/effect.toml)

<a id="wipe_tiles"></a>

### MRD Tiles Wipe

Reveals the Transition To layer tile by tile in a diagonal cascade as Progress moves from 0 to 100%. Cell Size sets the tile size in full-resolution pixels. Tile Fill picks how each tile changes over: Box Bloom and Round Bloom grow from the tile center, Solid switches the whole tile at once as the cascade reaches it. Softness feathers the fronts, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipeTiles` · [manifest](../effects/wipe_tiles/effect.toml)

<a id="swish_3d"></a>

### MRD Tumble 3D

Dissolves to the Transition To layer while both layers make a 3-D move: the outgoing layer pushes back by Z Distance (full-resolution pixels), rotates, swivels, tilts, shifts (percent of the frame), scales and shears, and the incoming layer arrives from the opposite of the same move. Rel Amp From / To scale each layer's share of the motion; Dissolve Width is the part of the transition (around the middle) over which the layers cross-fade. Camera Distance sets the perspective; Motion Blur (percent of the transition covered by the shutter) smears the move. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_Tumble3D` · [manifest](../effects/swish_3d/effect.toml)

<a id="wipe_weave"></a>

### MRD Weave Wipe

Reveals the Transition To layer as interlocking woven threads: one thread direction paints forward while the crossing direction paints sideways, alternating over-and-under per crossing as Progress moves from 0 to 100%. Band Size sets the thread width in full-resolution pixels, Angle rotates the whole weave, Softness feathers the fronts, and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed. Timing Gradient makes the pattern sweep across the frame in Gradient Angle's direction (0 downward, 90 left to right, whatever Invert says: Invert reverses the pattern's order); higher values narrow the moving band.

`MRD_WipeWeave` · [manifest](../effects/wipe_weave/effect.toml)

<a id="wipe_wedge"></a>

### MRD Wedge Wipe

Opens a wedge around Center, spreading symmetrically from the Start Angle direction until it fills the frame as Progress moves from 0 to 100%. Softness feathers the wedge edges and Invert reverses which side is revealed. Direction runs the wipe the other way (Wipe On: the Transition To layer first). Auto Transition runs it over the layer's length, from its first frame to its last (Progress is then ignored). Border draws a coloured band along the wipe edge and Glow lights it (Border Width, Softness, Shift and Glow Width in % of the wipe's travel; both fade in and out over the start and end of the wipe without moving it): Width Red / Green / Blue give the glow a coloured fringe, and Glow Noise boils it at Noise Speed.

`MRD_WipeWedge` · [manifest](../effects/wipe_wedge/effect.toml)

<a id="whip_pan"></a>

### MRD Whip Pan

A whip transition to the Transition To layer: the outgoing layer whips out — rotating by Rotate, shifting by Shift X / Shift Y (percent of the frame) and scaling to Scale — and the incoming layer whips in from the opposite move, cutting over within Dissolve Width (percent of the transition, around the middle). Whip chooses which layers move. RGB Split (full-resolution pixels) fringes the colors along the move, strongest mid-whip; Motion Blur (percent of the transition covered by the shutter) smears it. Frames at 0% and 100% are exact copies of the outgoing and incoming layers.

`MRD_WhipPan` · [manifest](../effects/whip_pan/effect.toml)

<a id="hyper_pull"></a>

### MRD Zoom Pull

Transitions to the Transition To layer with a hyperspace pull: the outgoing layer is pulled away from the camera, shrinking by up to Zoom Range stops (each stop halves the size) as it dissolves away, while the incoming layer rushes in from close up, shrinking to its normal size — one continuous move backward. Burst smears both along the zoom (a fraction of the zoom's own motion, sampled with Samples taps); Spin twists the move; Shake jolts the whole frame a little (Shake, full-resolution pixels at its peak; Shake Rate jolts per second). The edges of each layer are held where the zoom uncovers them. Frames at 0% and 100% are exact copies of the outgoing and incoming layers. (MRD Zoom Push moves the other way.)

`MRD_ZoomPull` · [manifest](../effects/hyper_pull/effect.toml)

<a id="hyper_push"></a>

### MRD Zoom Push

Transitions to the Transition To layer with a hyperspace push: the outgoing layer rushes toward the camera, zooming in by up to Zoom Range stops (each stop doubles the size) as it dissolves away, while the incoming layer arrives from far off, growing to its normal size — one continuous move forward. Burst smears both along the zoom (a fraction of the zoom's own motion, sampled with Samples taps); Spin twists the move; Shake jolts the whole frame a little (Shake, full-resolution pixels at its peak; Shake Rate jolts per second). The edges of each layer are held where the zoom uncovers them. Frames at 0% and 100% are exact copies of the outgoing and incoming layers. (MRD Zoom Pull moves the other way.)

`MRD_ZoomPush` · [manifest](../effects/hyper_push/effect.toml)


## Utility

<a id="depth_estimate"></a>

### MRD Depth Estimate

Estimates how far away everything in the picture is, from the video alone, and outputs it as a grayscale depth layer you can use as the Depth layer of any Z effect (Z Defocus, Z Blur, Z Glow, Z Fog, Z Comp ...). Method = Classic is a hand-built multi-cue estimator: it combines where things sit in the frame (a ground plane that recedes toward a horizon, a sky above it), atmospheric haze (distant things are hazier, flatter and less saturated), local sharpness (what is out of focus is farther or nearer than what is sharp) and, when the camera moves, motion parallax from neighbouring frames (what moves most relative to the rest is nearest). The cues are fused at a coarse grid (about 480 cells across) and brought back to full resolution along the picture's own edges (a guided filter), then averaged over Temporal Frames neighbouring frames so the result does not flicker. Near Is chooses which end of the gray scale is near (Black Is Near matches the Z effects' default Depth Is); Contrast and Gamma shape the map; Smoothing makes the depth follow image edges less closely; Show Overlay tints the picture with the depth (blue far, red near). The estimate is relative and monocular: it cannot know that a box stands on the ground, that a bright wall is not sky, or the size of anything, and it is least reliable on a flat, uniform or very busy picture — set the Horizon by hand when the automatic one is wrong, and use a rendered Z pass when you have one. Method = AI runs a trained neural network instead (Depth Anything V2 Small through Core ML, on the Neural Engine, about 25 ms a frame; Apple silicon / macOS only): it reads the picture the way a person does, so it handles smoke, interiors and flat scenes the cues above cannot, and the ground prior, atmosphere, sharpness and parallax controls (greyed out) do not apply; Temporal Frames, Smoothing, Near Is, Contrast, Gamma and Show do. Its raw output flickers from frame to frame on its own, so each frame is rescaled by a robust range and blended with its neighbours exactly like the Classic estimate. The model is a separate file (a Models folder next to the plug-ins, or ~/Library/Application Support/Meridian/Models); while it is missing the Method label says so and the Classic estimate is used instead.

`MRD_DepthEstimate` · [manifest](../effects/depth_estimate/effect.toml)

<a id="drop_shadow"></a>

### MRD Drop Shadow

Casts a soft black shadow behind the layer, offset by Direction and Distance and softened by Softness. Opacity sets the shadow's strength, and Shadow Only outputs the shadow by itself for separate compositing. The shadow extends past the layer's bounds. Shadow offsets are currently whole pixels.

`MRD_DropShadow` · [manifest](../effects/drop_shadow/effect.toml)

<a id="gamut_warning"></a>

### MRD Gamut Warning

Flags every pixel outside a legal range — too dark, too bright, or too saturated — with a striped warning color, so problem areas stand out before delivery. Other pixels can stay as they are, turn gray, or disappear. Stripe Size is in full-resolution pixels (0 = solid).

`MRD_GamutWarning` · [manifest](../effects/gamut_warning/effect.toml)

<a id="infill"></a>

### MRD Infill

Fills holes in the layer smoothly from what surrounds them — dust, dropouts, scratches, wires or logos marked by a Hole Matte layer (its luma or alpha above Threshold, feathered by Softness, grown by Expand Holes; Invert Matte flips it), or, with Fill: Transparent Areas, the layer's own transparent parts. The fill comes from a push-pull pyramid over the whole layer: kept pixels stay exact and each hole blends the colors around it, however large. Show Holes displays the matte in use. The spatial half of frame repair (MRD Frame Repair fills from neighbouring frames instead).

`MRD_Infill` · [manifest](../effects/infill/effect.toml)

<a id="layer_blend"></a>

### MRD Layer

Layers this layer (the foreground) over the Background layer with one of 27 blending operations (the standard compositing set plus Add, Subtract, Divide and Average). Each input's colors can first be remapped between its Darks and Lights colors and have its Saturation changed; Opacity fades the foreground.

`MRD_Layer` · [manifest](../effects/layer_blend/effect.toml)

<a id="math_ops"></a>

### MRD Math Ops

Applies a math operation to this layer's colors against a constant Value color or the Operand layer: add, subtract, multiply, divide, screen, difference, min, max, average and the rest of the blend-mode set. The layer's alpha is kept; Amount (times the operand layer's alpha) fades the result.

`MRD_MathOps` · [manifest](../effects/math_ops/effect.toml)

<a id="matte_tools"></a>

### MRD Matte Tools

Grows, shrinks, feathers and inverts the layer's own alpha matte. Feather (full-resolution pixels) blurs the matte; Softness is the width of the levels ramp applied after it (100% keeps a plain feather), and Choke moves that ramp — positive shrinks the matte, negative spreads it. Invert flips the matte; View Matte shows it as gray.

`MRD_MatteTools` · [manifest](../effects/matte_tools/effect.toml)

<a id="set_matte"></a>

### MRD Set Matte

Takes the layer's matte from another layer — its alpha or its luminance — with the same feather / choke / invert tools, and replaces or multiplies the layer's own alpha. Without a Matte Layer the layer's own luminance is used (a luma key). Feather (full-resolution pixels) blurs the matte; Softness is the width of the levels ramp applied after it (100% keeps a plain feather), and Choke moves that ramp — positive shrinks the matte, negative spreads it. Invert flips the matte; View Matte shows it as gray.

`MRD_SetMatte` · [manifest](../effects/set_matte/effect.toml)

<a id="z_comp"></a>

### MRD Z Comp

Layers this layer (A) over or under Layer B pixel by pixel, whichever is nearer according to two depth images: Depth A for this layer's objects and Depth B for Layer B's (e.g. Z passes rendered with each; Depth Is says which end is near; an unconnected depth reads as far away). Depth Offset A moves A back (or forward, negative) through B's depth; Softness blends the two orders where the depths are within that range of each other instead of cutting sharply. Show the Front Matte (white where A is in front) or the Depth Difference to line the passes up. Depth Source = Depth Layers uses the two depth images you supply (the original behavior and the default). Estimated (Classic) and Estimated (AI) work both depths out from the layers' own video instead: Depth A from this layer, Depth B from Layer B (the depth engine's multi-cue estimate, or a neural network, Depth Anything V2 Small through Core ML, which needs its model file: while it is missing the Depth Source label says so and the Classic estimate is used), each averaged over five frames; the two depth images are greyed out. Each estimate is relative to its own layer (0 = far, 1 = near within that picture), so two layers are compared by their own nearness, and Depth Offset A moves A back or forward through B; an unconnected Layer B has no depth and reads as far away, as before.

`MRD_ZComp` · [manifest](../effects/z_comp/effect.toml)

<a id="z_fog"></a>

### MRD Z Fog

Depth fog with a linear falloff: nothing in front of Near, rising evenly to Fog Amount at Far (percent of the depth range), in Fog Color. Depth Source chooses where the depth comes from: Depth Layer (only the Depth layer: with none connected there is no depth and no fog is added), Layer Brightness (the Depth layer, else this layer's own brightness: the original behavior and the default), Estimated (Classic) (the depth engine's multi-cue estimate of this layer's own video, as MRD Depth Estimate at its default settings, averaged over five frames) or Estimated (AI) (a neural network, Depth Anything V2 Small through Core ML: it copes with smoke, interiors and flat scenes the Classic cues cannot; Apple silicon / macOS, needs its model file, and while the model is missing the Depth Source label says so and the Classic estimate is used instead). With an Estimated source the Depth layer is greyed out and the depth is far = white, so leave Invert Depth off or turn it on to invert the estimate. Depth Smooth (full-resolution pixels) softens a noisy depth pass.

`MRD_ZFog` · [manifest](../effects/z_fog/effect.toml)

<a id="z_fog_exp"></a>

### MRD Z Fog Exponential

Depth fog with an exponential falloff, like real atmosphere: nothing in front of Near, then 1 - exp(-Density x distance past Near), up to Fog Amount, in Fog Color. Depth Source chooses where the depth comes from: Depth Layer (only the Depth layer: with none connected there is no depth and no fog is added), Layer Brightness (the Depth layer, else this layer's own brightness: the original behavior and the default; white = far, Invert Depth for white = near), Estimated (Classic) (the depth engine's multi-cue estimate of this layer's own video, as MRD Depth Estimate at its default settings, averaged over five frames) or Estimated (AI) (a neural network, Depth Anything V2 Small through Core ML: it copes with smoke, interiors and flat scenes the Classic cues cannot; Apple silicon / macOS, needs its model file, and while the model is missing the Depth Source label says so and the Classic estimate is used instead). With an Estimated source the Depth layer is greyed out and the depth is far = white, so leave Invert Depth off or turn it on to invert the estimate. Depth Smooth (full-resolution pixels) softens a noisy depth pass.

`MRD_ZFogExp` · [manifest](../effects/z_fog_exp/effect.toml)
