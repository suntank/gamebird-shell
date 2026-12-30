# Game Bird RC1 to RC2 update

Use this package on the **December 29 RC1 card** to keep your games, saves, setup and network settings. This is an offline Linux update. It requires the rootfs and GAMEBIRD-DATA partitions from the same card. It does not require SSH or a factory reset. Do not flash this archive or copy it to the Samba share.

1. Shut down Game Bird completely and remove the card. Use a reliable reader and back up your card first. Stop if the reader reports I/O errors.
2. On a Linux computer, extract the verified archive. Use the file manager to mount **rootfs** and **GAMEBIRD-DATA**. Keep both mounted and writable. Close file transfers. If the mount names differ, adjust the two paths in the commands below. Use the trusted extracted directory on your computer.
3. Run the first command without the apply flag for a read-only preflight. The second command repeats the checks and installs the update.

```sh
cd GameBird-RC1-to-RC2
sudo python3 -I install.py "/media/$USER/rootfs" "/media/$USER/GAMEBIRD-DATA"
sudo python3 -I install.py "/media/$USER/rootfs" "/media/$USER/GAMEBIRD-DATA" --apply
```

4. Wait for the success message. Safely eject **all** partitions, including bootfs. Insert the card into the powered-off handheld and switch it on. Allow the library to rescan.

The installer checks the filesystem IDs, the card pairing, the RC1 kit receipt, the files being replaced and the update contents. It adds five empty directories when needed. It writes only the specified binaries, release records, new system profiles, source and licenses. An already updated card should report zero files to install. If a preflight check fails, inspect the indicated files before making any changes. An interrupted update can be retried with the same verified package on a healthy card. Each file is replaced atomically. The full update spans two partitions, so wait for it to finish before removing power.

## Using the library

Enable Samba in **Tools → Network Access** and open the GameBird share with the credentials shown on the handheld. Use these folders for games you have permission to use. No additional BIOS is required.

| System | Folder | Formats | Handheld picture | Buttons |
| --- | --- | --- | --- | --- |
| Game Boy | `gb` | .gb | 240 × 216 | D-pad, A, B, Start, Select |
| Game Boy Color | `gbc` | .gbc | 240 × 216 | Same as Game Boy |
| Game Boy Advance | `gba` | .gba | 240 × 160 | Same plus L and R |
| NES | `nes` | .nes | 240 × 180 | A, B, Start, Select, X and Y for turbo A and B |
| Sega Genesis | `genesis` | .md, .gen, .bin | 240 × 180 | Y/B/A send A/B/C. L/X/R send X/Y/Z. Select sends Mode. |

Use the direction pad for all five. Select + Start exits the game. Start + Up or Down changes volume. Single-game ZIP or 7z archives belong in their system folder. Try the uncompressed file if an archive fails to launch. Leave PlayStation disc tracks with their cue sheet in `psx`. Loose ambiguous files in the share root are ignored.

The system carousel lists systems that have a visible game. The background scan normally picks up changes within a few seconds. You can also use **Tools → Rescan Library**. Enable **Show hidden games** in Settings to recover a system whose games you hid. New battery saves live under `gamebird-shell/data/saves/<system>` on the data partition.

Keep the cartridge source and license notices with each copy. See `data/gamebird-shell/licenses/cartridge/README.md` in this package for versions, source and installation instructions.
