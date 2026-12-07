# Custom merc portraits and camouflage

## Drop-in custom merc portraits

Put the normal PNG and its companions in `game/data/portraits/custom/` and restart the game. Prefix the filename with `m_` for the male picker or `w_` for the female picker. A file without either prefix appears in both. Use a unique name after the prefix, with up to 63 ASCII letters, digits, hyphens or underscores. Campaigns remember that name, so keep it when updating artwork.

For example, `m_slate.png` is the normal portrait and `m_slate-camo.png` is its camouflaged sheet. The normal PNG can be a 148×69 animation sheet or a 56×50 still. The camo PNG uses the 148×69 sheet layout. Optional siblings are `m_slate-face.png` (28×29 tactical portrait and blink strips), `m_slate-mouth.png` (84×25 tactical speech poses), and `m_slate-talk.png` (280×25 death animation strip).

## Preserved material

The local archive `source/resources/portrait-authoring.zip` preserves project-relative paths. Extract it into a scratch checkout to inspect the historical scripts. Some write outputs when imported, use hard-coded working paths, or read JSON files pointing to the original generation session. Keep the approved masters as the starting point for reproducing a face. The archive is local and ignored by Git. The shipped sheets and the camouflage tools are in Git.

From the repository root, extract the archive to a fresh scratch directory to restore the approved masters and painted base copies at their original relative paths.

```powershell
Expand-Archive -LiteralPath source/resources/portrait-authoring.zip -DestinationPath temp/portrait-authoring-restored
```

The approved masters are under `source/resources/custom-merc-portraits` inside the extracted folder. The painted base PNGs are under `source/resources/camo`. Copy the relevant files into a scratch checkout if an older review or registration tool expects those working folders.

## Custom portraits 200–221

1. Start with `source/resources/custom-merc-portraits/prompts.txt`. The original generation used a mosaic of JA1 A.I.M. portraits for framing, expression, light and the VGA colour ramps. A second reference guided the casting. Each portrait was painted at high resolution, then reduced. The approved masters and animation artwork are in that same folder. The original prompt, per-ID revisions, comparison boards, background replacements, and the six later additions are preserved under `temp/imp-painting` in the archive.
2. The historical converters expect the masters at `art/custom-merc-portraits`. In a scratch checkout, copy the approved masters there. The conversion scripts use Python, Pillow, NumPy and the installed JA1 `DAT/MAIN.DAT`. Use `second-pass.py` for the revised framing and tone curve. Its crop removes 2.5% at each side and 3.5% at top and bottom, then uses a Lanczos fit with centering (0.5, 0.35). The tone curve is 269 × (channel / 255)^0.90, clipped to 255. Unsharp mask settings are radius 0.75, strength 48%, threshold 2. The pilot (216) and surgeon (221) keep the full frame. See `six-additions/convert-new.py`.
3. The converter samples the large-face palette from the stock archive and the small-face palette from FACES.PCX. It chooses the nearest permitted index by squared RGB distance weighted 2:3:1. It produces the 56×50 face and 28×29 tactical portrait. The 280×25 death strip ends on the original skull frame. Speaking animation is a separate step.
4. For the eye and mouth poses, see `temp/portrait-motion/animate.py`, the saved landmark JSON, palette array, and the per-face sheets. The animator works at 12× resolution before sampling the native regions. The archive also preserves the later iris, hair, mouth, and tonal corrections under `portrait-finish`, the portrait 200 review, and the shipped results in `game/data/portraits/custom`. Compare against those results after editing. The early converters alone precede the final manual corrections.

## Camouflage

The shipping implementation and its pigment choices are in `editor/tools/build-camo-portraits.cjs` and its sibling camo tools. The neutral face occupies 56×50 pixels on a 148×69 native sheet. Eye poses begin at sheet x=56, mouth poses at x=102. Each portrait has a hand-adjusted skin boundary. The pigment routines choose the portrait-specific wash, study, patches or brush layout. They shade the underlying face and follow its native animation. The builder checks the clean sheet against the SHA-256 recorded with its mouth contours and protects features such as Boss's cigarette in each speaking pose.

The original authoring route used `register-camo-bases.cjs` with the stock MAIN.DAT and authored base faces. Its review page shows the original, painted, and registered face. Its mask editor exports `camo-mask-guide.json` in the ja-camo-boundary-v2 format, with one 56×50 byte mask per named portrait. The final builder takes the portrait names and masks from the tracked guide in `source/resources/camo`. It reads the clean sheets from the original game archive or the game's loose assets. To build into a scratch folder, run:

```powershell
node editor/tools/build-camo-portraits.cjs 'D:/Games/Jagged Alliance/DAT/MAIN.DAT' 'temp/camo-rebuild/data' 'temp/camo-rebuild/review.html'
```

Compare the rebuilt PNGs to the shipped versions under `portraits/camo`, `portraits/custom`, and the individual merc folders. Stock and drop-in roster merc filenames include the clean sheet’s RGB fingerprint. Custom-player camo sheets use the normal portrait’s stem followed by `-camo.png`. The preserved archive includes the finished camouflaged faces and their poses, pigment code, mouth contours, and editor templates. The original mask editor retained all 95 portrait boundaries in Firefox local storage under japlus-camo-boundary-editor-v2. The decoded guide now lives at `source/resources/camo/camo-mask-guide.json`. The tactical sprite editor also retained its separate guide, preserved alongside it. The archive includes 95 base PNGs reconstructed from the finished neutral painted faces, cropped from the upper-left 56×50 pixels of each shipped sheet. They preserve the final appearance. Earlier brushwork and draft edits cannot be inferred from those crops. The shipping builder derives paint from the guide and the clean sheets. A scratch rebuild using that builder reproduced all 95 shipped sheets with zero RGB differences across 970,140 pixels, including all 570 expression strips.

The standalone portrait masking tool is saved at `editor/tools/camo-mask-editor.html`. Open it directly in a browser. It embeds all 95 portraits and the recovered guide. Use **Save guide** to export edits. The earlier **Apply jungle camo to portraits** chat confirms the original editor path was `temp/camo-portraits-qa/camo-mask-editor.html`. A copy at that path also lets Firefox recognize its existing local edits.
