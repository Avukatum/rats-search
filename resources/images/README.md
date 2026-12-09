# Image Resources

This directory contains image resources for Rats Search Qt.

## Required Images

The following images should be added here:

1. **rat-logo.png** - Main application logo (from original rats-search)
   - Copy from: `../resources/rat-logo.png`
   - Size: Recommended 256x256 or larger

2. **icon.png** - Application icon
   - Should be a smaller version of the logo
   - Size: 128x128 or 256x256

## Adding Images

To add the images:

1. Copy `rat-logo.png` from the main rats-search resources folder
2. Create `icon.png` (can be same as logo or custom design)
3. Rebuild the project to include resources

## Alternative

If images are not available, you can:

1. Remove references from `resources.qrc`
2. Use Qt's default icons instead
3. Add your own custom images

The application will work without these images, but icons may not display.

## Current v17 icon roles

- `window-icon.png` (300 × 300 RGBA): the title bar and system tray, automatically scaled by Qt; original 300 × 220 artwork centered on a transparent square without distortion.
- `icon.png` (512 × 512 RGBA): square application artwork, also used in the migration splash.
- `../icon.ico`: Windows executable icon, containing 16, 24, 32, 48, 64, 72, 96, 128 and 256 px representations of the square artwork. The Windows resource script already references this file.
- The horizontal logo and legacy icon copies are unchanged. The macOS ICNS is unchanged.
