# Map zoom (#275)

One lane shares Camera, MapRenderer and the battlefield input path.

1. Apply Z1 and Z2 in Camera, hexToScreen and pixelToHex. Keep the full
   view unchanged and share the camera with all map input and animation.
2. Use Z3 to select native sheets in the existing loaders and gridCell.
   Preserve the minimap's full-sheet source. Extend the existing outline,
   label and report passes, including day and night reload.
3. Route Z1 through the menu dispatcher and startButtonPress. Check
   click feedback, keyboard, picking, scroll limits, assets, reports and
   the overview. Run the full suite, annotations and scripted mutations.
