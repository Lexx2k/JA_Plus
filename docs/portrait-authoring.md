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

## Authoring speech for a new portrait

Start with the exact 56×50 resting face from the game sheet. Compare its four states side by side with a JA1 merc and a Deadly Games merc of similar angle and facial hair. Fox and Mouse are useful for a front-facing lip line. Cliff and Bob show how a moustache meets the upper lip. Check the original frames in order before drawing. The game selects complete poses during speech, so any pose can follow any other.

| State | Source rectangle on the 148×69 sheet (x, y, width, height) | Typical shape |
| --- | --- | --- |
| Rest | 0, 0, 56, 50 | Approved closed mouth |
| 1 | 102, 0, 46, 20 | Slight parting with a thin strip of shaded teeth |
| 2 | 102, 20, 46, 20 | Smaller opening between the same outer folds |
| 3 | 102, 40, 46, 20 | Wider opening, dark interior below the upper teeth, jaw lowers |

Use zero-based coordinates. Copy the full speech rectangle onto a fresh resting face at (5, 30) for every preview. A 46×20 strip includes skin, hair and jaw right down to the last row. Keep the nose and outer edges registered.

### Drawing the lower face

1. Trace the resting lip seam column by column, including both corners, the adjoining cheek folds and any facial hair. Keep those folds as anchors. Narrow the visible opening from the inside. Preserve the skin texture and the line connecting each corner to the mouth. Flat skin-coloured fills on either side erase the folds and make the lips look pasted on.
2. Draw one continuous opening per pose at native resolution. Use a short, shaded band of warm grey or tan for visible teeth, darker ends and a single connected shadow underneath. Inspect the palette indices after reduction. Remove isolated bright teeth, dark corner dots, old lower-lip highlights and gaps in facial hair.
3. Carry the original lower lip, highlights and shadow down together. Taper movement to zero at the corners. Open the gap along the original curve and draw the mouth interior in that gap. Keep movement small on the first two poses. Carry the chin highlight and jaw edge down on the wide syllable. For a moustache, separate the hair from the cheek folds and lower jaw. Use the resting hair as the source for every pose. Lift the arch and both tips together with the upper lip. On Spanner the lift ranges from a fraction of a pixel on the narrow syllable to one pixel on the wide syllable. Ease the movement into the roots below the nose and the skin beyond the tips. Preserve the spacing between the tips and the texture of the hair. Keep the shadow under the arch connected. Use the painted expression for the shape of the opening and shaded teeth. Avoid a uniform stripe of teeth or sampling the lower lip into the hair.
4. Use the original roster as a scale check. Across JA1 slots 0–59 and nine DG mercs, the median chin displacement is 0, 0, 1 pixel for poses 1–3 in both sets. Median widths of the traced oral interiors are 10, 9, 12 pixels in JA1 and 9, 8, 11 in DG. These are guides for judging a new face. Preserve individual expression and perspective.
5. Produce the tactical poses from the finished clean frames. Recheck the lips by hand after conversion to the tactical palette. A single bright pixel can become a flashing tooth at 28×25. Each third of the 84×25 mouth strip is a complete face. Preserve the resting upper face exactly. In a merc pack these files are `portrait.png` and `portrait-mouth.png`. The ten-frame `portrait-talk.png` is the death sequence.

### Review before installation

- Reopen the exported PNGs. Compare rest, 1, 2 and 3 at native size and at integer nearest-neighbour zoom. Inspect isolated lower-face crops as well as the entire head. Step directly between rest and each pose, then between 2 and 3. Check both corners, teeth, whisker tips, chin light and jaw outline for leftover pixels. A count of changed pixels cannot detect a second lip line.
- Check the actual colour image as well as a difference view. A detached dark fleck can survive from the resting mouth, while painting over the corners creates a smooth patch on each cheek. Trace both corner folds into the new opening. For Triage and Spanner, compare rows 30–41 of each pose to rest. The outside regions (Triage x ≤ 23 and x ≥ 38, Spanner x ≤ 12 and x ≥ 42) should match exactly on the clean and camouflaged faces. For Spanner, alternate the narrow and wide frames directly. Watch each tip in turn on the detail and tactical portraits. A fixed tip makes the hair look stiff. Sideways movement makes it stretch. Check that the hair rises with the upper lip while the jaw drops independently. Choose the anchors from the resting anatomy for other portraits.
- Recheck the four mouth-interior traces in `editor/tools/camo-mouth-contours.json` against the new clean frames. The first entry is rest. Each run is `[y, left, right]`, inclusive, in face coordinates. Record the SHA-256 of decoded 148×69 RGB data after tracing. Preserve the user's painted mask. Rebuild camouflage from the clean sheet and check every eye and mouth pose against it. Fully excluded pixels should match the clean pose.
- In the generated review page choose **Talk**, pause and step through the frames, then watch **Slow** and normal playback. Compare normal and camouflaged faces. Check the separate tactical strip at 28×25 and test an A.I.M. conversation in game. If a ghost appears in the clean frames, correct those first and regenerate the tactical strip, contours and camo.
- An edited clean sheet changes the pack's camo filename. Install the matching fingerprinted PNG with the new clean and tactical sheets. Move the superseded camo file to a scratch backup. Reopen the installed sheets and confirm that the neutral face and blink frames stayed intact.

## Camouflage

The shipping implementation and its pigment choices are in `editor/tools/build-camo-portraits.cjs` and its sibling camo tools. The neutral face occupies 56×50 pixels on a 148×69 native sheet. Eye poses begin at sheet x=56, mouth poses at x=102. Each portrait has a hand-adjusted skin boundary. The pigment routines choose the portrait-specific wash, study, patches or brush layout. They shade the underlying face and follow its native animation. The builder checks the clean sheet against the SHA-256 recorded with its mouth contours and protects features such as Boss's cigarette in each speaking pose.

The original authoring route used `register-camo-bases.cjs` with the stock MAIN.DAT and authored base faces. Its review page shows the original, painted, and registered face. Its mask editor exports `camo-mask-guide.json` in the ja-camo-boundary-v2 format, with one 56×50 byte mask per named portrait. The final builder takes the portrait names and masks from the tracked guide in `source/resources/camo`. It reads the clean sheets from the original game archive or the game's loose assets. To build into a scratch folder, run:

```powershell
node editor/tools/build-camo-portraits.cjs 'D:/Games/Jagged Alliance/DAT/MAIN.DAT' 'temp/camo-rebuild/data' 'temp/camo-rebuild/review.html'
```

Compare the rebuilt PNGs to the shipped versions under `portraits/camo`, `portraits/custom`, and the individual merc folders. Stock and drop-in roster merc filenames include the clean sheet’s RGB fingerprint. Custom-player camo sheets use the normal portrait’s stem followed by `-camo.png`. The preserved archive includes the finished camouflaged faces and their poses, pigment code, mouth contours, and editor templates. The original mask editor retained all 95 portrait boundaries in Firefox local storage under japlus-camo-boundary-editor-v2. The decoded guide now lives at `source/resources/camo/camo-mask-guide.json`. The tactical sprite editor also retained its separate guide, preserved alongside it. The archive includes 95 base PNGs reconstructed from the finished neutral painted faces, cropped from the upper-left 56×50 pixels of each shipped sheet. They preserve the final appearance. Earlier brushwork and draft edits cannot be inferred from those crops. The shipping builder derives paint from the guide and the clean sheets. A scratch rebuild using that builder reproduced all 95 shipped sheets with zero RGB differences across 970,140 pixels, including all 570 expression strips.

The standalone portrait masking tool is saved at `editor/tools/camo-mask-editor.html`. Open it directly in a browser. It embeds the roster and its saved masks. Use **Save guide** to export edits. For a drop-in merc, the guide key is `merc-<folder>.png`, for example `merc-triage.png`. The builder accepts a guide file as the fourth argument after the review page. To update selected portraits, pass a copy containing only their entries and merge only those entries into the project guide. Browser exports can omit or change unrelated masks. The earlier **Apply jungle camo to portraits** chat confirms the original editor path was `temp/camo-portraits-qa/camo-mask-editor.html`. A copy at that path also lets Firefox recognize its existing local edits.
