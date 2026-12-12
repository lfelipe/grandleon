# Roadmap & Open Work

This file tracks the open user-facing roadmap for Grandleon. Completed releases are summarized in [README.md](README.md) and under `release/`.

## 0.7 (release validation)

- **Windows native desktop checks**: Complete end-to-end testing of the downloadable Windows build and optional console-builder launcher on native Windows hardware.
- **Android hardware checks**: Additional physical phone/tablet verification across screen sizes, controllers, and Wi-Fi LAN reconnection edge cases.
- **Console hardware checks**: Test exported `.z64` (4 MiB and 8 MiB Expansion Pak) and `.bin`/`.cue` images on additional real Nintendo 64 and PlayStation hardware setups.

## Toward 1.0

- **Flagship 1.0 demo campaign**: Design and playtest a dedicated flagship campaign to succeed *Steel and Cedar*.
- **Interactive creator tutorials**: Guided step-by-step walkthroughs inside the Campaign Creator for first-time authors.
- **Custom audio import/export**: Let creators bundle custom music and sound effects across PC, Android, Nintendo 64, and PlayStation exports.
- **Creator UI for advanced engine features**: Expose tracked weapon durability (`startingWeaponCopies.uses`), on-map mid-battle merchants (`battleMerchant`), and fog-of-war sight radius (`alliedSightRadius`) directly in the editor forms.

## Future

- **Online co-op beyond local LAN**: Internet multiplayer support on top of the existing host-authoritative LAN protocol.
- **iOS**: iOS support is a future project.
- **Custom external art pack importer**: In-app importer building on the `art/` replacement contract.
