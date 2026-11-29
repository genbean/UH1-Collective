# Changelog

HeliSR Configurator and the HeliSR firmware have their own version numbers, both [semantic](https://semver.org): the patch number for fixes, the minor number for new features, the major number for changes that break settings files or need a new app and firmware together. The app's is in `configurator/src/version.h`, the firmware's is `HSR_FIRMWARE_VERSION` in `firmware/HeliSR/src/shared/helisr_config.h`. Releases are tagged `vX.Y.Z` with the app's version.

## App 1.1.0, firmware 1.0.1 (2026-11-29)

App:
- Fixed: the app crashed when a logical button's Physical drop-down was opened, or opened again after picking from another row, while "Automatically set physical button when pressed" was on.
- New: `HeliSRConfigurator --logic [seconds]` watches the board's live data and checks every logical button against its input and function (Button normal, Switch center, the toggle switch types) while you flip the switches.
- New UI test: `--ui-combo-test` opens and picks from the Buttons page's Physical and Function drop-downs.

Firmware:
- Fixed: the live data the app shows came in two parts built a few milliseconds apart, so a switch flipped between them showed its input and its logical button out of step for one update. Both parts now come from the same moment, and the board has 22 more bytes of stack to spare.

Settings files, the USB protocol (1) and the settings layout (v2) are unchanged: profiles and boards from 1.0.0 work as they are.

## App 1.0.0, firmware 1.0.0

The first version.
