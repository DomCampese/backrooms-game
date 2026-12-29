# Adding a 3D model

Models are ordinary glTF files (`.glb`), embedded in the game by the build and
loaded through `ModelAsset`.

1. **Export from Blender, or any glTF exporter**, as a single `.glb` with its
   textures inside. Use triangles, with at most 65,535 vertices per part, one
   skeleton, up to 256 joints and four weights per vertex. Apply transforms and
   bake animations. Avoid bones that stretch unevenly, and morph targets, which
   raylib doesn't support.
2. **Put it in `assets/models/`** and record its author, link and licence, both
   beside it and in `CREDITS.md`. The build embeds every `.glb` there.
3. **Load it** with `ModelAsset::load("models/name.glb")`. One loaded model can
   be drawn many times. To animate it, find a clip by name, sample it, and call
   `update()` before drawing. Two copies in different poses need two instances.
4. **Call `unload()`** before the window closes.

Our shader approximates metal and roughness, so expect a model to look a little
different here than in Blender.

End each animation with a short hold on its last pose. raylib samples clips every
17 ms and can otherwise stop just before the end. raylib 5.5 also bends surface
normals wrongly on skinned models, and `ModelAsset` corrects that.

The revolver has its own preparation script, which reproduces its left-opening
reload. Other models don't need one.

`make regression` covers loading, blending and the revolver's animations.
`make benchmark-animation` measures the cost of animating. One held model is
cheap, but a crowd hasn't been tested, so measure before adding one.
