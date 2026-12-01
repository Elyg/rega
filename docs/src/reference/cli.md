# Command line

```text
rega [OPTIONS] [paths...]
```

## Paths

| Argument | Opens |
|----------|-------|
| *(none)* | the browser, in the current folder |
| `shots/` | the browser, in that folder |
| `render.exr` | the viewer, on that image |
| `'shot.####.exr'` | the viewer, on the sequence (each `#` one digit) |
| `'shot.#.exr'` | the sequence, whatever its padding |
| `a.exr b.exr …` | the viewer, on all of them (`n` / `p` step) |
| `a.exr:label=top:main` | the image, with a [label](../panes/annotations.md#labels-from-the-command-line) |

Quote patterns with `#` so the shell leaves them alone. A plain frame path
(`shot.1001.exr`) opens just that frame.

## Options

| Option | Does |
|--------|------|
| `--diff A B` | compare A with B: A, B and \|A − B\| tiled. Repeat for more pairs; paths can carry labels. See [Compare](../viewer/compare.md) |
| `--dump FILE` | print the layers, channels and metadata, then exit |
| `--doctor` | check the terminal and tmux setup for images and copy, then exit (1 if a check fails). See [Terminal setup](../setup.md) |
| `--gui` | open in [a window](../window.md) of its own instead of the terminal (not in the static Linux binary; on Windows always) |
| `--tutorial` | render the sample images into `~/.cache/rega/tutorial` (first run) and open them with a guide. See [tutorial](../tutorial.md) |
| `--graphics MODE` | `auto` (default), `kitty` or `halfblock`; or set `REGA_GRAPHICS`, e.g. for rega started by another tool. See [setup](../setup.md) |
| `--transfer MODE` | how kitty images reach the terminal: `auto` (default) picks `shm` (shared memory) locally outside tmux, `file` (temp files) in tmux, `direct` (inline) over ssh. Change it only if images stay blank; or set `REGA_TRANSFER` |
| `--link-rate SIZE` | bytes a second the ssh link is assumed to carry until measured, e.g. `20M`; playback sending images inline is paced to the link (default `4M`, `0`: unpaced, unmeasured) |
| `--terminal-cache SIZE` | terminal image memory frames played over ssh may keep there, e.g. `512M`: a loop's second pass sends no pixels (default `256M`, under kitty's and Ghostty's 320 MB; `0`: off) |
| `--cache SIZE` | memory for decoded images, e.g. `8G` or `512M` (default `4G`, at least `64M`) |
| `--chooser-file FILE` | `o` in the browser writes the chosen paths to FILE and exits. See [picking files](../browser.md#picking-files-for-other-tools) |
| `--cwd-file FILE` | on exit, write the last folder to FILE |
| `--version` | print the version and licence notice |
| `-h`, `--help` | print the options |

## Files rega keeps

| Path | What |
|------|------|
| `~/.cache/rega/tutorial/` | the tutorial's images |
| `~/.local/state/rega/annotations` | [annotations](../panes/annotations.md), between sessions |
| `~/.local/state/rega/colour` | the [colour](../panes/colour.md) choices, per config |
| `~/.local/state/rega/backdrop` | the [backdrop](../viewer/display.md#backdrop) |
| `~/.local/state/rega/window` | [the window](../window.md)'s size, text size and last folder |
| `~/.local/state/rega/recent` | the window's recent items |

`$XDG_CACHE_HOME` and `$XDG_STATE_HOME` move them. They, and the log
(`~/.cache/rega/rega.log`, or `$REGA_LOG`), name the files viewed, so rega
creates them readable by their owner only.

## Environment

| Variable | Effect |
|----------|--------|
| `OCIO` | the OpenColorIO config to show images through |
| `REGA_LOCAL_ONLY` | `1`: for sites where images must stay on the machine holding them. rega refuses to run over ssh, where frames and copied text go to the terminal's machine, and never copies to the terminal's clipboard (in tmux, copies stay in tmux's buffer) |
| `REGA_MAX_MEGAPIXELS` | the largest frame rega will load, in megapixels (default 1024); a file's header can claim any size |
| `LC_TERMINAL` | names the terminal behind a tmux on the other side of ssh (`ghostty`, `kitty`): turns kitty graphics on there |
