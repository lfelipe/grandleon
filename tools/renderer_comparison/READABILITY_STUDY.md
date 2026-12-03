# Grandleon readability study

1. Extract the ZIP and verify its contents against `SHA256SUMS`. Open
   `index.html` directly in a browser with H.264 playback. Use a physical keyboard,
   a display that fits the selected capture and the participant's usual viewing
   distance. Keep that setup fixed within each comparison. Use browser full
   screen if needed.
2. Choose an anonymous participant code, record the display model, viewing
   distance and relevant accessibility settings, then select the study and
   player. Within each study and player, assign participants to A, B, C and D
   in repeating order. Keep groups balanced within each display setup. Each
   participant sees only one study and player. Keep the assignments and answer
   key out of the participant's view.
3. Ask the participant to read the on-screen instruction and start the
   capture. Target recognition uses one five-second still and takes the first
   Space press as recognition time. Combat motion uses two silent clips in
   distinct layouts and records up to two Space presses per clip at their
   displayed video times. Ask for first impressions and let the participant
   answer in their own words. If a capture was interrupted, record the
   interruption separately and use a fresh participant for that group.
4. Download the result JSON before closing or reloading. Keep the first
   answers, missing marks and uncertainty. The result records the capture
   digests, display viewport, pixel ratio, arm, order and timing. Use the
   capture digests to tie a result to the archived media. The session runs
   locally and sends no results.

## Scoring

For target recognition, the correct target is the Upper Bridge Guard at
`(5,2)`. Score whether the first answer identifies that guard or unambiguously
describes its position. Within each player, display and motion group, compare
day with dusk for first-answer accuracy, recognition time among correct
answers and confidence. A correct answer without a mark still counts for
accuracy.

For combat motion, in Greywater Mara first hits the Upper Bridge Guard. The
guard then counters and hits Mara. In Cedar Deepwood Rowan first hits the
sword fighter, who then counters and hits Rowan. Accept descriptions that
unambiguously identify each fighter. Score the ordering and recipient of
each hit from the first answers. Keep video position marks with each answer
and retain reports about ground contact, silhouettes and highlights. Analyze
each layout, player and display separately and check whether the first or
second position explains an apparent motion effect. Compare the results with
the native renderer measurements before adopting an art or animation change.

| Group | Target recognition | Combat motion order |
| --- | --- | --- |
| A | Day, full motion | Greywater full, Cedar Deepwood reduced |
| B | Dusk, full motion | Greywater reduced, Cedar Deepwood full |
| C | Day, reduced motion | Cedar Deepwood full, Greywater reduced |
| D | Dusk, reduced motion | Cedar Deepwood reduced, Greywater full |

The stills cover one layout. This round tests first exposure in that layout,
with lighting comparisons across participants. The clips test both motion
settings in two layouts, with the corrected PlayStation combat camera.
Use separate play sessions for placing and recognizing overlays, reading
battle history and evaluating panning comfort. The clips cover the forecast,
both impacts and return to the board.
