# Android Auto + CarPlay: installing

*[Italiano](INSTALLAZIONE.it.md)*

Version 5, for testing. For the Renault MediaNav Evolution with software **9.1.3**. **Only while parked**, with the engine running or a charger connected.

## Preparing the stick

1. Use an **empty** stick (FAT32).
2. Copy all files of the zip to its top folder, not into a folder of their own.
3. If Android Auto is not in the unit yet, add your own `aa_cert.pem` and `aa_key.pem`. If it is, the program takes them from there. CarPlay works without them.

## Installing

1. Switch the unit off completely and on again, with no phone connected.
2. Plug in the stick. The installer starts by itself. If it does not, start `mn2_button.exe`.
3. **Choose the language:** Yes = Italian, No = English. It is used by the installer, the button, Android Auto and CarPlay.
4. The program tells you what it found: an earlier version, the old Android Auto that stands alone, CarPlay keys. Then it asks before it installs or updates.
5. Answer the other questions:
   - **Button at power on?** Yes to have it every time. Starting by itself needs it, too.
   - **Start by themselves?** Yes: connecting the phone is enough. From then on the unit's iPod functions no longer see the iPhone on the cable. No: tap the button first.
   - **Remove the old Android Auto?** Only if there is one. Yes deletes it after its certificate was copied. No leaves it in the unit, not running.
6. Wait for "Done", remove the stick and do what the last message says.

## Updating, or changing the language

Plug in the stick with the new files, **with no phone connected**, and answer Yes. "Keep the present settings?" Yes keeps everything; No asks for language, button and start again. The CarPlay keys and the certificate stay.

If the last message says **SWITCH THE UNIT OFF AND ON**, do that before you connect a phone: an old driver stays in memory until then.

## Using it

- **Connect the phone unlocked.** An iPhone opens CarPlay, an Android phone opens Android Auto. USB debugging is not needed.
- If it was connected already at power on, unplug it and connect it again.
- **First time with an iPhone:** tap Trust, enter the passcode, then Allow. Once for each iPhone.
- **Android does not open:** tap the USB notification on the phone, choose "File transfer", unplug and connect again.
- It starts with any Android phone, also one that you only want to charge.
- **Closing:** hold the top left corner for 3 seconds. To open it again, unplug the phone and connect it again.
- **Button:** drag it where you like. Holding it for 3 seconds closes it, and nothing starts by itself until the next power on.

## Going back

- **At once:** switch the unit off and on. The USB drivers only stay in memory until then.
- **Removing everything:** start `mn2_remove.exe` from the stick. It only removes our files, puts the old Android Auto's start back if that is still there, and asks about the CarPlay keys.
- After five failed starts in a row the button stays away by itself.

## What is written

| Where | What |
|---|---|
| `\Storage Card4\MN2Auto` | Programs, settings and reports |
| `\Storage Card\iTaskMgr.exe` | The small starter, only if you say Yes. The factory has no such file |
| `\Storage Card4\cp_pair.bin`, `cp_id.bin`, `cp_phone.bin` | The CarPlay keys |

No Renault file is replaced. Ten of them are compared before and after, and the result goes to `mn2_check.txt` on the stick.

## Reports

Plug the stick in again after a test: `cp_report.txt`, `aa_report.txt` and `mn2_report.txt` are copied by themselves. They may contain personal data, so do not publish them. **Never give `cp_pair.bin` to anybody**: it holds a private key that opens access to your iPhone.
