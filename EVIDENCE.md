# Project test record

## Step 1

Test date 2026-11-18. Advanced Map Generator 0.1.0.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | MSVC 19.38.33130.0, CMake 3.27.2-msvc1, and Ninja 1.11.0 built the DLL, generator library, and heightmap tool. |
| Plugin initialization in the game | Pass | WRSR 1.1.1.13, Steam build 24922914, and TesmioLoader b0.3.7. The loader called the plugin with API 4. The plugin log shows a baseline pass. |
| Stock Random Map menu | Pass | The stock setup opened from Custom Game. A later screenshot from the user shows that its check mark opens Random Map Settings before a world loads. |
| Test landscape files | Pass | The heightmap contains one hill. A second run gave the same SHA-256. |
| New-game flow reads the test landscape | Pending | The Step 1 test ended at the stock menu. See Step 2 for the separate Terrain Editor import. |
| Map inputs and mod menu handoff | Pending | The stock controls are known. The map inputs to world creation and the method to load the test landscape need the Step 2 check. |
| Stock automatic customs placement | Pass in 0.3.8 | See Step 4 for the placement calls, faction codes, and reload results. |

## Build

Run this command from the project folder in PowerShell.

```powershell
.\build.cmd
```

The script runs these commands in the x64 developer environment.

```bat
call "%ProgramFiles%\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
cmake --preset windows-x64
cmake --build --preset windows-x64
```

Before the preset used Release for its compiler check, the Debug check stopped with MSVC error C1902 from the program database manager. With `CMAKE_TRY_COMPILE_CONFIGURATION=Release`, configuration and all six Ninja build actions passed. A second run passed with no work to do.

Use `dumpbin` from the x64 developer environment to check the DLL.

```bat
dumpbin /headers /exports /dependents build\windows-x64\AdvancedMapGenerator.dll
```

The DLL has machine type `8664` and exports `TsmPluginApiVersion` and `TsmPluginInit`. Its SHA-256 for this test was `953a0b411f18565ea1f477666a0f66f5be38b4851198945e1c9974fbdeb6e909`.

The build uses the TesmioLoader b0.3.7 API 4 header, tag `tesmioloader0.3.7`, commit `44503399c85586b07feb53e98ee8556c5aa32f2f`. The copy in `third_party/tesmio` has SHA-256 `33c9fae4acb1041708c7b1b4675b0eb4740f0af737e7a1968c0acb0c325fff3c`. The upstream license file is in the same folder. [Release](https://github.com/MaxLegend/TesmioLoader/releases/tag/tesmioloader0.3.7) · [Pinned header](https://github.com/MaxLegend/TesmioLoader/blob/44503399c85586b07feb53e98ee8556c5aa32f2f/src/tesmio_api.h)

```powershell
$rev = '44503399c85586b07feb53e98ee8556c5aa32f2f'
$base = "https://raw.githubusercontent.com/MaxLegend/TesmioLoader/$rev"
New-Item -ItemType Directory -Force -Path 'third_party/tesmio' | Out-Null
Invoke-WebRequest -Uri "$base/src/tesmio_api.h" -OutFile 'third_party/tesmio/tesmio_api.h' -TimeoutSec 15
Invoke-WebRequest -Uri "$base/LICENSE" -OutFile 'third_party/tesmio/LICENSE' -TimeoutSec 15
Get-FileHash -LiteralPath 'third_party/tesmio/tesmio_api.h', 'third_party/tesmio/LICENSE'
```

## Game session

The Steam app manifest `appmanifest_784150.acf` shows build `24922914`. The launcher and game menu show `1.1.1.13`. The executable has PE timestamp `6A8D4087`, image size `00A9D000`, and SHA-256 `4df5fbecc75300e3b843ae4e6426761c84ae2e989321c011c6f560be79122125`. The plugin checks the loaded executable name, x64 machine type, PE timestamp, image size, and host API.

Stage a copy of the installed launcher and loader in the project. Use a test configuration with the Advanced Map Generator DLL as the only plugin and with VFS off. Start Steam before the game check. Close any running game session before the launch.

```powershell
$game = 'D:\SteamLibrary\steamapps\common\SovietRepublic'
$installed = Join-Path $game 'tesmioloader\build'
$plugins = New-Item -ItemType Directory -Force -Path 'build/tesmio-smoke/plugins'
$runtime = $plugins.Parent.FullName
Copy-Item -LiteralPath "$installed\tesmiolauncher.exe", "$installed\tesmioloader.dll" -Destination $runtime
Copy-Item -LiteralPath 'build/windows-x64/AdvancedMapGenerator.dll' -Destination $plugins.FullName
@('[tesmioloader]', 'version=b0.3.7', 'version_check=1', 'trace_reads=0', 'log_game=1',
  'vfs=0', 'probe_map=0', 'probe_texel=0', 'plugins=1', 'menu_patch=1') |
    Set-Content -Encoding ascii -LiteralPath "$runtime\tesmioloader.ini"

$launcherArgs = @('--game', "$game\SOVIET64.exe", '--dll', "$runtime\tesmioloader.dll")
$find = Start-Process -FilePath "$runtime\tesmiolauncher.exe" -WorkingDirectory $runtime `
    -ArgumentList ($launcherArgs + '--find') -WindowStyle Hidden -PassThru -Wait `
    -RedirectStandardOutput "$runtime\launcher-find.log" -RedirectStandardError "$runtime\launcher-find.err"
$find.ExitCode

$session = Start-Process -FilePath "$runtime\tesmiolauncher.exe" -WorkingDirectory $runtime `
    -ArgumentList ($launcherArgs + '--nogui') -WindowStyle Hidden -PassThru `
    -RedirectStandardOutput "$runtime\launcher.log" -RedirectStandardError "$runtime\launcher.err"
if ($session.WaitForExit(10000)) { $session.ExitCode }
Select-String -LiteralPath "$runtime\tesmioloader.log" -SimpleMatch 'advanced-map-generator'
```

Both launcher commands returned `0`. The release check stayed on. The launcher used the installed game executable. The game wrote its normal log and configuration in the game folder. The test kept the DLL, test loader configuration, and loader logs in the workspace. The test did not open or start a republic.

| Staged file | SHA-256 |
| --- | --- |
| `tesmiolauncher.exe` | `6174cebb109e0708591622dea408e7808336adaf75e09c53dd4e046268d243bf` |
| `tesmioloader.dll` | `6573a6d6c0db7b43d5ac5567d6b9944f37374a26bf76e75191fa6c4fe79d348a` |

`build/tesmio-smoke/tesmioloader.log` contains these lines.

```text
[20:44:17.200] advanced-map-generator 0.1.0 initialized. Host API 4. WRSR 1.1.1.13 baseline check passed.
[20:44:17.200] plugin   Advanced Map Generator 0.1.0    from AdvancedMapGenerator.dll
```

## Stock menu

1. From **Main Menu**, select **Custom Game**.
2. Select the **Random map** tile. Select the check mark at the bottom right.
3. The **Random Map** screen opens. Set the game options here. The check mark has the tooltip **Start a new game**.
4. Select that check mark. The user's screenshot shows that it opens **Random Map Settings**.

The **Random Map** screen shows overall difficulty, population, money amount, realistic mode, unsatisfied citizens reaction, energy management, water management, waste management, maintenance, seasons, building fires, global events, pollution, education simulation, crime and justice, traffic simulation, research, day and night cycle, vehicle availability, and year of start. The Step 1 game session showed **Easy** and **1970** and ended on this screen.

**Random Map Settings** shows lake amount, hill amount, terrain height, tree density, forest amount, rivers, and initial buildings. **Don't build anything** was selected in the screenshot. The screen has a **«** button at the top left and four illustrated buttons at the bottom right. The actions of the four buttons and the final new-game handoff still need a game check.

The plugin entry point is **Random Map Settings**. The stock game manages the preceding gameplay screen and applies its settings when the world starts.

## Test landscape

The stock heightmap is 2048 × 2048, with a 128-byte DDS header and R32F samples. The two stock resource maps are 1024 × 1024. Their DDS headers specify 32 bits per pixel and R, G, B, and A masks of `000000FF`, `0000FF00`, `00FF0000`, and `FF000000`. Check the resource types and coordinate directions in the game before use.

Run these commands to prepare the disposable landscape in a new folder.

```powershell
$blank = 'D:/SteamLibrary/steamapps/common/SovietRepublic/media_soviet/terrainblank'
$fixture = Join-Path $PWD 'build/fixtures/step1-hill'
if (Test-Path -LiteralPath $fixture) { throw 'The test landscape already exists.' }
New-Item -ItemType Directory -Path $fixture -Force | Out-Null
.\build\windows-x64\make_test_heightmap.exe "$blank/heightmap.dds" "$fixture/heightmap.dds"
if ($LASTEXITCODE -ne 0) { throw 'The heightmap tool failed.' }
Get-ChildItem -LiteralPath $blank | Where-Object Name -ne 'heightmap.dds' |
    Copy-Item -Destination $fixture -Recurse
Get-FileHash -LiteralPath "$fixture/heightmap.dds"
```

The fixture has 37 files. Its DDS header and length match the stock heightmap. The hill center is at sample `(640, 896)`. Its radius is 320 samples. The center sample increased from `0.22222222` to `0.5422222`. Samples at `(960, 896)` and `(0, 0)` kept their stock values. The heightmap SHA-256 is `c61547a6ea9d9440b45a0cf1762e3dcaa962b3ec757262a46bc438aec1a9baa7`.

The tool returned `1` for an existing destination and for a stock resource map as input. The existing file kept its hash. The resource map test produced no output. The fixture still has the blank landscape's collision, quadtree, and preview files. Use the heightmap as input to a terrain initialization or import test before using the fixture as a playable map.

## Step 2. Map settings panel and editor import

Test date 2026-11-18. WRSR 1.1.1.13, Steam build 24922914, TesmioLoader b0.3.7, API 4, and Advanced Map Generator 0.2.0.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | `./build.cmd` built the 0.2.0 DLL. |
| Panel entry | Pass | **Advanced Map Generator** appeared on **Random Map Settings** before a world loaded. The preceding gameplay screen showed its stock controls. |
| Mouse, keyboard, and stock input | Pass | The panel opened by mouse and closed with **Back** and **Escape**. A click at the stock Back button position had no effect while the panel was open. The stock Back button worked again after the panel closed. |
| Return from a world | Pass | The panel opened again after **Quit to menu** from a disposable Terrain Editor world. |
| Terrain Editor import | Pass | The DDS file imported from the workspace. The minimap showed one hill. The terrain cursor read 375.46 m near the peak. |
| New-game handoff | Pass | Version 0.2.2 loaded the test hill through the stock new-game flow twice in one session. The user confirmed roads and the selected start years. |

### Build and test setup

Run `./build.cmd` and use the launcher commands in [Game session](#game-session) with the rebuilt DLL. The DLL used for the editor and return test had SHA-256 `22f40212368789eea629482541329276fb61c41a8111159a3d59cdfb2a08218d`. The loader log for that run is `build/tesmio-smoke/step2-editor-session.log`. The final DLL passed the panel entry and Escape checks after a restart. It has SHA-256 `88f21be79640421c1942f19f396ec0b11a86df2af9fa5ca1758d5564b37dc724`. See `build/tesmio-smoke/tesmioloader.log`.

The overlay uses Dear ImGui 1.92.8 from the local RepublicMP checkout at commit `630775724abd5e3346eb59f9c66e2873128d74a4`. The Dear ImGui license is in `third_party/imgui/LICENSE.txt`. [Source revision](https://github.com/E3418/RepublicMP/tree/630775724abd5e3346eb59f9c66e2873128d74a4/third_party/imgui)

The plugin checks the executable bytes for the map settings title call and menu routine. It also checks the engine display function and its table entry. The overlay shows its entry button only after the map settings title draws. While the panel has focus, the stock map settings routine pauses so its direct mouse input has no effect.

One intermediate build crashed in the loader's display trampoline at offset `0x6`. The copied instruction read a bad address. The current build calls the original display function through its validated table entry. A separate intermediate build let a click reach the stock Back button. The current build pauses the stock routine while the panel is open. The test log for the display failure is `build/tesmio-smoke/step2-display-trampoline-failure.log`.

### Repeat the editor import

1. From **Main Menu**, select **Workshop**, then **Terrain Editor**. Start a new disposable terrain.
2. Open **Terrain** in the left sidebar. Select the icon beside **Replace heightmap DDS**.
3. In the file picker, select `D:\dev\wrsr-advanced-map-generator\build\fixtures\step1-hill\heightmap.dds`.
4. Check the minimap for a single hill. In the test, the terrain scale was 700 m and the offset was −4 m. The cursor value near the peak agrees with about 375.56 m from the DDS sample.
5. Open **Settings**, select **Quit to menu**, and confirm. The test exited without a save. No file in the game folder is necessary for DDS import.

The minimap placed the hill left of and below center. This agrees with increasing sample columns to the right and increasing sample rows toward the top of the minimap. A road and building collision check remains open.

### New-game handoff test build

Advanced Map Generator 0.2.2 builds on Windows x64. Both in-game launches passed. The DLL has SHA-256 `3ffd2f4f784e3628eebb44aa491e64c27073729e93ee27e9b4402ad5d2e005be`.

| Check | Result | Evidence |
| --- | --- | --- |
| Build and DLL exports | Pass | `./build.cmd` built the DLL. `dumpbin /headers /exports` showed x64 and all three TesmioLoader exports. |
| Native target checks against installed files | Pass | The two loading calls refer to the same `KERNEL32.dll` `Sleep` import. The new-game call between them refers to the stock terrain generator. The collision call and the three DirectX 11 texture table entries match the installed files. |
| Test DDS | Pass | A repeat produced the same SHA-256. The shared DDS reader rejected the resource-map format. Sample validation rejected an added NaN. The tool replaced the stock blank map's one NaN at `(1280, 208)` with the adjacent flat height before it generated the new fixture. |
| Runtime handoff and world startup | Pass | The 0.2.2 log shows that the plugin applied the test heightmap before the stock collision rebuild. Resource generation followed and the game completed initialization. The user's screenshot shows one hill left of and below the minimap center and a population of zero. |
| Roads and start years | Pass | The user confirmed road behavior and that the game used the selected start years. The first screenshot shows 1 January 1970. |
| Repeat launch | Pass | The same loader session shows two heightmap applications and two completed world initializations. |
| Difficulty | Pending | Check that the game uses the difficulty selected on the stock gameplay screen. |

The test replaces samples after the stock terrain generator fills the heightmap. The stock path then rebuilds collision and updates the quadtree. The stock code generates resources and places objects after this terrain pass. The plugin supplies the height samples for one default map launch. The stock game applies its own gameplay options.

The 0.2.1 loader log reached **Generating random terrain** and reported an access violation while reading address `0x10`. The 0.2.1 wrapper forwarded only one argument. The stock call supplies three floating-point arguments and a fifth byte argument that controls the branch at the crash site. The 0.2.2 build removes the generator wrapper. It uses the two verified loading calls to mark the terrain pass and leaves the stock generator call intact. The saved failure log is `build/tesmio-handoff/step2-0.2.1-crash.log`.

The staged runtime is `build/tesmio-handoff`. It has the same test loader settings as Step 1 and contains only the 0.2.2 plugin. The file `amg-test-heightmap.dds` next to the loader has SHA-256 `286f09b2b02cc62a71aabae2a84934268afadac18efa17e41f2495fd85a855e7`.

The first successful run on 2026-11-18 is in `build/tesmio-handoff/step2-0.2.2-first-pass.log`. The plugin applied the heightmap at `21:34:02.655`. The game completed initialization at `21:34:25.849`.

The repeat run is in `build/tesmio-handoff/step2-0.2.2-repeat-pass.log`. The plugin applied the heightmap at `21:37:07.004`. The game completed initialization at `21:37:30.184`.

1. Start Steam. Close any running game session. Run the command below from the project folder.
2. Select **Custom Game**, then **Random map** and the check mark. On the stock gameplay screen, select a different start year from the current selection so that the test can check it. Select the next check mark.
3. On **Random Map Settings**, select **Advanced Map Generator**, then **Use test heightmap**. Check for **Test ready**. Leave **Don't build anything** selected and choose the rightmost map button. Its tooltip is **Create new default map**.
4. Check for a single hill on the minimap, left of and below the center. At a point near the hill, check that a road preview follows the ground. Confirm the selected start year in the game. Return to the main menu without saving and repeat.
5. In the loader log, find `applied the test heightmap before the stock collision rebuild`. If the plugin reports `skipped`, or if the game crashes or loads a different terrain, keep the handoff pending and record the log and what appeared on screen.

```powershell
$runtime = (Resolve-Path '.\build\tesmio-handoff').Path
$game = 'D:\SteamLibrary\steamapps\common\SovietRepublic\SOVIET64.exe'
& "$runtime\tesmiolauncher.exe" --game $game --dll "$runtime\tesmioloader.dll" --nogui
```

## Step 3. Seeded terrain and preview

Advanced Map Generator 0.3.0 builds on Windows x64. The DLL in `build/tesmio-terrain/plugins` has SHA-256 `30fd56ef51885e7f15410b04229721d0adfe2208932c4e0453cb1f2e8653e6ba`. The user tested it on WRSR 1.1.1.13 and TesmioLoader b0.3.7. The test log is `build/tesmio-terrain/step3-0.3.0-game-check.log`.

| Check | Result | Evidence |
| --- | --- | --- |
| Repeat the same seed and settings | Pass offline | Two `generate_terrain.exe` runs for the inland reference produced SHA-256 `8eb339289bf7166217420669abadd47e6a328efca27051a590dd9107f6e6fc52`. |
| Change the seed | Pass offline | The two coastal reference files with seeds 1 and 2 had different hashes. Both kept the water and coast estimates within 0.1 percentage point of their targets in the full DDS. |
| Inland and coastal water | Pass offline | The full DDS measured 18.17% water and 0% coastal border inland. It measured 21.92% water and 30.01% coastal border for the coastal reference. Both are within 0.5 percentage point of the targets. |
| Hill count, rise, and slope | Pass offline | A request for zero hills kept the 32 m base peak. Changing the requested rise from 160 m to 260 m changed the DDS peak from 191.88 m to 291.93 m. On the dry map with one hill, slope targets of 15° and 6° gave maximum estimates of 14.54° and 5.67°. |
| Limits and conflicting settings | Pass offline | The tool accepted both endpoints of the seed range and rejected an overflow and 101% water. A request for 0% water and 100% coastal border gave 1.94% water and 100% coastal border. The 440 m hills at 2° did not fit. |
| Preview and map launch | Pass in game | The user's inland and coastal screenshots show the same lake, coast, and hill positions in the previews and loaded maps. The log shows two inland launches and one coastal launch. The heightmap was applied before collision rebuilt in all three runs. |
| Topography view on flat land | Pass in 0.3.1 | The user confirmed that the 32.25 m flat land fixed the white areas seen in 0.3.0. |
| Collision and placement | Pass in 0.3.3 | The user confirmed road and building placement on the generated map. The log shows that the plugin applied the heightmap before the stock collision rebuild and that the game initialized. See `build/tesmio-game-cursor/step3-0.3.3-terrain-placement-check.log`. |
| Difficulty | Pending in game | Check that the game uses the difficulty selected on the stock gameplay screen. |

The playable area estimate uses the stock 20 km world and an approximately 2 km inset. The stock new-game generator sets the terrain scale to 600 m and the vertical offset to −120 m before the collision rebuild. The installed executable contains those values at `0x90AFAC` and `0x90B61C`. The DDS conversion uses those values and treats 0 m as water level. Verify the water line and heights in the loaded game. The reported hill slope estimates use the final grid after shaping and account for bilinear interpolation within each cell.

Provisional controls are water and coast from 0% to 100%, zero to 12 hill regions, rise from 20 m to 440 m, and slope from 2° to 45°. The terrain can fit fewer hills when water, steepness, or the available land limits placement. Use the displayed water, coast, and hill estimates to check the result.

### Build and export the reference maps

Run these commands from the project folder. Use new output names if the files already exist.

```powershell
.\build.cmd
$tool = '.\build\windows-x64\generate_terrain.exe'
& $tool '.\build\fixtures\step3-calibrated\inland.dds' 1 18 0 5 160 15
& $tool '.\build\fixtures\step3-calibrated\inland-repeat.dds' 1 18 0 5 160 15
& $tool '.\build\fixtures\step3-calibrated\coastal.dds' 1 22 30 5 160 15
Get-FileHash -LiteralPath '.\build\fixtures\step3-calibrated\inland.dds', '.\build\fixtures\step3-calibrated\inland-repeat.dds'
```

For a separate editor test, open the DDS with **Terrain → Replace heightmap DDS**. Use a terrain height of 600 m and an offset of −120 m when you compare the editor with the new-game map.

### In-game check

1. Start Steam and close any open game. Launch from `build/tesmio-terrain` with the command below.
2. Open **Custom Game → Random map**, select the check mark, and complete the stock gameplay screen. Use the next check mark to open **Random Map Settings**. Keep **Don't build anything** selected.
3. Open **Advanced Map Generator** and select **Preview**. With the default values, expect about 18% water, 0% coastal border, and five hills. This action must keep the game on the panel. Change **Coastal border** and check that the old preview has an out-of-date message. Set it back to 0% and select **Generate**.
4. When the menu shows **Terrain ready**, select the rightmost map button, **Create new default map**. Compare the minimap with the preview. Check a road preview on a slope and a building preview on flat ground. Check the gameplay settings that you selected.
5. Quit to the main menu without saving. Repeat with **Water coverage** at 22% and **Coastal border** at 30%. Keep seed 1 and the other default values. The preview and map must show water that reaches the playable border.
6. Check `build/tesmio-terrain/tesmioloader.log` for the seed and estimates, `finished the test terrain pass`, and `Game initialized`.

```powershell
$runtime = (Resolve-Path '.\build\tesmio-terrain').Path
$game = 'D:\SteamLibrary\steamapps\common\SovietRepublic\SOVIET64.exe'
& "$runtime\tesmiolauncher.exe" --game $game --dll "$runtime\tesmioloader.dll" --nogui
```

### Topography fix in 0.3.1

The installed DirectX 11 contour shader uses the fractional part of twice the elevation. The 32.00 m flat land was on a contour. Version 0.3.1 sets the flat land to 32.25 m. This puts it halfway between two contours and keeps it flat.

`./build.cmd` passed. The staged DLL in `build/tesmio-topography/plugins` has SHA-256 `f4514d6d218235ec60fac9ae51e14caadee1ab81e12f9fd47b6cac308badb09a`.

The inland and coastal DDS files in `build/fixtures/step3-topography` have the same water pixels as their 0.3.0 references. Their hill count, water coverage, and coastal border estimates stayed the same. The inland output repeated with SHA-256 `821d71f74c4d557b5b208a148c1688cc9663b45bc18d19e3479be26c67774a1b`. The dry reference measured 32.25 m across its flat land, 0.25 m from the nearest contour.

The user confirmed the Topography fix in game. The test log is `build/tesmio-topography/step3-0.3.1-game-check.log`. It shows plugin version 0.3.1, the completed terrain pass, and game initialization.

### Cursor fix in 0.3.2

The user reported that the game cursor was hidden behind the generator panel. The overlay now draws a cursor above the panel while it is open and above the launcher when the pointer is over it. The game controls the Windows cursor.

`./build.cmd` passed. The staged DLL in `build/tesmio-cursor/plugins` matches the build output and has SHA-256 `fd20e83501ae45ed316f56595d5fdc50c724926bdb3a17934f48aaae4f550ea3`.

The user reported that the pointer was visible with the default overlay shape. The test log is `build/tesmio-cursor/step3-0.3.2-game-check.log`. It shows version 0.3.2 and the panel opening.

```powershell
Set-Location 'D:\dev\wrsr-advanced-map-generator'
$runtime = (Resolve-Path '.\build\tesmio-cursor').Path
$game = 'D:\SteamLibrary\steamapps\common\SovietRepublic\SOVIET64.exe'
& "$runtime\tesmiolauncher.exe" --game $game --dll "$runtime\tesmioloader.dll" --nogui
```

### Game cursor image in 0.3.3

The overlay loads `media_soviet/editor/cursor.png` from the installed game. It draws the image above the generator panel and its launch button. If the image cannot load, the default overlay pointer stays available.

`./build.cmd` passed. The installed image is 128 × 128 pixels and contains transparency. The staged DLL in `build/tesmio-game-cursor/plugins` matches the build output and has SHA-256 `2e44daf8b79300577bebc779fcbc01473aca28ff68c53ac257218095cbf6700a`.

The user confirmed that the cursor works in game. The test log is `build/tesmio-game-cursor/step3-0.3.3-game-check.log`. It shows version 0.3.3, `loaded the game cursor image`, and the panel opening.

```powershell
Set-Location 'D:\dev\wrsr-advanced-map-generator'
$runtime = (Resolve-Path '.\build\tesmio-game-cursor').Path
$game = 'D:\SteamLibrary\steamapps\common\SovietRepublic\SOVIET64.exe'
& "$runtime\tesmiolauncher.exe" --game $game --dll "$runtime\tesmioloader.dll" --nogui
```

## Step 4. Customs house placement

| Check | Result | Evidence |
| --- | --- | --- |
| Stock customs houses on generated terrain | Pass in 0.3.3 | The user reported that the stock customs houses work normally on the generated map. |
| Base-game house types and connections | Pass offline | The installed building definition files give the road and rail counts below. |
| Stock land house placement | Pass in 0.3.5 | The stock new-game path added 18 land customs houses on the four borders of the default generated map. |
| Faction codes | Pass in 0.3.6 | Code 3 is Western and maps to the blue border and dollars. Code 4 is Soviet and maps to the red border and rubles. The air house names identify both codes, and all 18 land houses used the code for their border. |
| Land customs generation phase | Pass in 0.3.7 | The map had two air houses before city generation and 18 additional land houses after city generation. |
| Placement call and angle | Pass in 0.3.8 | All 18 land customs calls matched the final houses by type and position. The input angles differ by border and house type. The final angles differ by up to 2.81° from the input angles in this test. |
| Road and rail connections after save and reload | Pass in 0.3.5 | The user confirmed that both connections worked before and after a reload. The loader log records the new test save and successful game initialization after reload. |
| Trade currencies for both factions | Pass in 0.3.5 | The user confirmed that the red border used rubles and the blue border used dollars. Trade used the same currencies after reload. |

### Stock house types

The files in `media_soviet/buildings_types` give these base-game types. Each also has the same number of connections of each kind on the border side.

| File | Name ID | Road | Rail |
| --- | --- | --- | --- |
| `zoll_sahy.ini` | 6400 | 1 | 0 |
| `zoll_siatre.ini` | 6401 | 1 | 1 |
| `zoll_milhost.ini` | 6402 | 3 | 3 |

The stock `terrainblank/buildings.bin` starts with a count of two and contains the air customs entries `zoll_air_west` and `zoll_air_soviet`. A baseline test log shows that the game imports buildings before it generates terrain. Compare the two runtime readings to find when land customs houses first appear.

### Read-only check in 0.3.4

On WRSR 1.1.1.13, Steam build 24922914, the new-game path calls the city generator at `0x437D40`. The loading pause at `0x437D61` follows that call and uses the same `Sleep` import as the terrain pause. The native building loop at `0x437DA8` reads the list at `0x9E6A18` and `0x9E6A20`, the type pointer at building offset `0x318`, and category 2 at type offset `0x360`. The check uses these locations and the origin at building offset `0x350`, also recorded in the local Earthworks native bindings. It reads the building list on the loading thread and logs the type and origin. It makes no changes to houses or their connections.

`./build.cmd` passed. The staged DLL in `build/tesmio-customs/plugins` matches the build output. Its SHA-256 is `a22c01159a19a57854fee88201b601d102f8da07f04a583e918a61bee060ccd7`.

The map loaded and both readings ran. Each reported zero houses and zero unreadable entries. The test log is `build/tesmio-customs/step4-0.3.4-game-check.log`. The native parser compares `$TYPE_CUSTOMHOUSE` at `0x10F0B4` and writes category `0x14` at `0x10F0CB`. The category 2 filter used in 0.3.4 makes the zero counts inconclusive.

### Asset name check in 0.3.5

The probe matches the stock `zoll_` and `DLC3_customs_` asset names, including mirrored forms. It logs the raw category for each match and the total number of building slots at each checkpoint. `./build.cmd` passed. The staged DLL in `build/tesmio-customs-names/plugins` matches the build output. Its SHA-256 is `e4b5291f7e9d0619740ccab05e7673108e435f696ae6c5fb8ecb317877585526`.

The in-game check passed on the default map with seed 1. The log is `build/tesmio-customs-names/step4-0.3.5-game-check.log`. Before terrain generation it showed two air customs houses. After city generation it showed the same two air houses and 18 land houses. The land houses were five `zoll_sahy`, four `zoll_siatre`, and nine `zoll_milhost`. There were four on each X border and five on each Z border, at ±8,000 m. All 18 had an origin height of 32.25 m. All 20 houses reported category 20. Both readings had zero unreadable entries, and the game completed initialization.

The reload log is `build/tesmio-customs-names/step4-0.3.5-reload-check.log`. The loader wrote the manifest for `2658 - COMRADE`. During reload the game reported read errors for `replace_history.bin` and `usedveh.bin`, then reported `Game initialized`. The user confirmed that the road and rail connections worked on both sides of the reload.

Launch the test build. On **Random Map Settings**, use **Don't build anything**. Open **Advanced Map Generator**, select **Generate** with its default values, then select **Create new default map**. After the user reports that the map loaded, read the `before terrain` and `after city generation` lines in the local loader log.

```powershell
Set-Location 'D:\dev\wrsr-advanced-map-generator'
$runtime = (Resolve-Path '.\build\tesmio-customs-names').Path
$game = 'D:\SteamLibrary\steamapps\common\SovietRepublic\SOVIET64.exe'
& "$runtime\tesmiolauncher.exe" --game $game --dll "$runtime\tesmioloader.dll" --nogui
```

### Placement call check in 0.3.6

On WRSR 1.1.1.13, the city generator calls the building placement routine at `0x2BAD60` from four border loops. The call sites are `0x4E7EC6`, `0x4E84B6`, `0x4E89C6`, and `0x4E8E98`. The second argument points to the type data and starts with its asset name. The routine reads the placement position and angle from world offsets `0xF6C` and `0xF94`. It reports placement status at world offset `0x11A10`.

For a building of category 20, the code at `0x2D47CF` reads the building transform, calls `0x411580` for both faction borders, and compares the returned distances. The store at `0x2D4845` puts code 3 or 4 in the building field at `0x9EC`. The trace records the raw code. Compare it with the house locations and trade currencies in game before using the code as a faction identifier.

Version 0.3.6 checks the four call sites and the routine prologue. The trace forwards the stock calls and logs the type, position, angle, and status. After city generation, it also logs each house's stored faction code and local Z axis. The trace makes no changes to the stock placement inputs.

`./build.cmd` passed. The four call instructions and the prologue matched the installed executable. The staged DLL in `build/tesmio-customs-trace/plugins` matches the build output. Its SHA-256 is `8899aa920ecbe5fa9872930ad96fa866ebd0795cef99a169a30db40d2b7e2b10`.

The runtime log is `build/tesmio-customs-trace/step4-0.3.6-game-check.log`. The hook installed and the map loaded. The log gave code 3 for `zoll_air_west` and the nine land houses on the positive X and Z borders. It gave code 4 for `zoll_air_soviet` and the nine land houses on the negative X and Z borders. The final local Z axes varied by asset on some borders. The four selected call sites gave no customs trace entries, so the log cannot yet match input angles to the final transforms.

### Placement phase check in 0.3.7

Version 0.3.7 records the caller of each customs call to `0x2BAD60` from the game executable during an armed default map launch. It also counts all placement calls and unreadable types. The verified loading pause at `0x437D2E` adds a building-list reading just before city generation. This reading can show whether the stock game places the land houses earlier in the load.

`./build.cmd` passed. The staged DLL in `build/tesmio-customs-phases/plugins` matches the build output. Its SHA-256 is `ffdc494b6838e6d988f5dea4817a2386902ad2969e342fb9eafd361d05192a98`.

The log is `build/tesmio-customs-phases/step4-0.3.7-game-check.log`. The building list had two slots before terrain generation and before city generation. Both slots contained air customs houses. After city generation it had 31 slots and 20 customs houses, including 18 land houses. The routine at `0x2BAD60` ran 29 times. All input category fields were readable, and none matched category 20. The equal counts of calls and new slots do not identify which calls added land houses. The game completed initialization.

### Unfiltered placement check in 0.3.8

Version 0.3.8 logs the input asset name, category, position, angle, status, and slot counts before and after each of the first 256 placement calls. It records calls with any input category. Compare the inputs and slot counts with the final land customs houses. The trace makes no changes to the stock placement inputs.

`./build.cmd` passed. The staged DLL in `build/tesmio-customs-inputs/plugins` matches the build output. Its SHA-256 is `3f88041ce2a010138980b6915934473e76a49cba4953f102c422712315c0c8dd`.

The game check passed on the default map with seed 1. The log is `build/tesmio-customs-inputs/step4-0.3.8-game-check.log`. The trace recorded 28 calls and 28 new building slots. All 18 land customs calls returned status `-1` and each added one slot. The final snapshot matched each of the 18 records by asset name and all three position coordinates. The remaining 10 calls placed electrical transformers. The game completed initialization.

| Border | Faction code | Call RVA | Road-only and standard road-and-rail input angle | Large road-and-rail input angle |
| --- | --- | --- | --- | --- |
| X = +8,000 m | 3 | `0x4E7EC6` | 270° | 180° |
| X = −8,000 m | 4 | `0x4E84B6` | 90° | 0° |
| Z = −8,000 m | 4 | `0x4E89C6` | 360° | 270° |
| Z = +8,000 m | 3 | `0x4E8E98` | 180° | 90° |

The trace logs input angles in radians. The final local Z axis matched the input angle to the precision of the log for ten land houses. For eight it was about 2.81° lower. Use the type-specific angle and verify the connectors when Step 6 changes placement.

The category field at offset `0x360` was verified on the final building type descriptor. Reading the same offset on the placement input did not give the final category. This caused the false zero in 0.3.7 and the false customs count in the 0.3.8 totals. Version 0.3.9 counts the calls by stock asset name and removes the invalid field from the input trace. `./build.cmd` passed for 0.3.9. The DLL SHA-256 is `789ddee8ad16ebc61309de66b78ec132c0f869429aedd7875ea5fb952dd75bb8`. The 0.3.9 log format has not been checked in game.

Use the default generator settings and **Don't build anything**. In **Advanced Map Generator**, select **Generate**, then select **Create new default map**. Read the local log after the user reports that the map loaded.

```powershell
Set-Location 'D:\dev\wrsr-advanced-map-generator'
$runtime = (Resolve-Path '.\build\tesmio-customs-inputs').Path
$game = 'D:\SteamLibrary\steamapps\common\SovietRepublic\SOVIET64.exe'
& "$runtime\tesmiolauncher.exe" --game $game --dll "$runtime\tesmioloader.dll" --nogui
```

## Step 5. Deposits and gravel

| Check | Result | Evidence |
| --- | --- | --- |
| Reference coal site | Pass offline | The seed 1 reference heightmap has flat land at 32.25 m across the test patch and its margin. |
| Resource map and texture calls | Pass offline | The installed game uses the first resource texture at game object offset `0xF00`. The `TextureAccesGetTexel` and `TextureAccesSetTexel` exports match the expected DirectX 11 entries. |
| Coal location and persistence | Pass in 0.4.0 | The screenshot shows the coal square at the expected minimap location and the mine preview on it. The user confirmed that the patch survived reload. |
| Reference coal richness bytes | Pass in 0.4.0 | The texture readback and the saved DDS match the center, band, and outside values. The test did not record numeric values from the mine preview. |
| Generated coal, iron, oil, uranium, and bauxite | Save and reload passed in 0.4.2 | Both saved resource maps matched the live texture checksums. The user confirmed that the deposits stayed visible after reload. Per-resource placement previews still need checks. |
| Coal availability | Pass in 0.4.1 | The user confirmed that the coal layer was empty with coal off. The saved coal-off map had zero coal texels, and both saved maps matched the live texture checksums. |
| Resource dropdown | Fail in 0.4.1, pass in 0.4.2 | Version 0.4.2 gives the panel focus when it opens. The user confirmed that all deposit controls worked in game. |
| Seeded gravel | Save and reload passed in 0.4.4 | The saved mask matched the live checksum. It contained exactly five planned patches and zero gravel outside them. The user confirmed that the patches stayed visible after reload. |
| Quarry preview, placement, and production | Pass in 0.4.4 | The user confirmed that the quarry preview responded to the gravel patch and that placed quarries produced resources before and after reload. |

### Reference coal test in 0.4.0

The test uses `reference_coal=1` in the `[test]` section of `advanced-map-generator.ini` in the test runtime. The installed map files supply 1,024 × 1,024 resource textures. At `0x437CF3`, the stock resource generator has closed both textures, and tree generation has not started. The plugin uses the stock texture access functions to change the coal component of `resourcemap`. The native getter and setter exchange the low and third bytes between game colors and mapped texture data. The plugin uses the coal component in the low byte of the game color. [TesmioLoader deposit component and texture access notes](https://github.com/MaxLegend/TesmioLoader/blob/master/docs/05-deposits.md)

On the test map, the only coal patch is a square centered at resource texel `(256, 675)`. This is near world X = −5,000 m and Z = +3,184 m. The outer square is 49 texels wide and uses byte value 96. The inner square is 25 texels wide and uses byte value 192. All other coal values are zero. The test keeps the other resource components at their stock values. The runtime checks the generated heightmap across the patch before it writes, then reads the center, band, and outside values from the open texture.

`./build.cmd` passed. The staged DLL in `build/tesmio-deposits/plugins` matches the build output. Its SHA-256 is `0248327043b0c4f6ea87ec904071465058c81871194bdd14b15aaf498723a072`.

The 0.4.0 log reports center 192, outer band 96, and outside 0. It records the `13996 - COMRADE DEPOSIT CHECK` save and game initialization after reload. The saved 1,024 × 1,024 `resourcemap.dds` matched the expected coal byte at every coordinate. It had 625 center texels at 192, 1,776 band texels at 96, and 1,046,175 texels at zero. Its SHA-256 is `5c8616e7dbfceb986a97b1a8b586a02984d3428001e98acc59d6c940c6202b8b`.

The log and screenshot are `build/tesmio-deposits/step5-0.4.0-coal-check.log` and `build/tesmio-deposits/step5-0.4.0-coal-preview.png`.

Use the default generator settings, including seed 1, and keep **Don't build anything** selected. Generate the default map. Turn on the coal layer in the minimap and find the square about a quarter of the way from the left and a third of the way down. Compare the coal mine preview at the center, in the outer band, and outside the square. Save under a new test name and reload it. Check the coal layer again. Read the local log and the saved resource map after the user reports the result.

```powershell
Set-Location 'D:\dev\wrsr-advanced-map-generator'
$runtime = (Resolve-Path '.\build\tesmio-deposits').Path
$game = 'D:\SteamLibrary\steamapps\common\SovietRepublic\SOVIET64.exe'
& "$runtime\tesmiolauncher.exe" --game $game --dll "$runtime\tesmioloader.dll" --nogui
```

### Seeded deposits in 0.4.1

The **Deposits** controls set availability, richness, area, and spacing for each resource. The defaults are 75% peak richness, 1 km2 per patch, and 2 km between centers of the same type. The default counts are five coal, five iron, four oil, three uranium, and three bauxite. The limits are 0–100% richness, 0.25–4 km2 area, and 0–6 km spacing. Same-type patches stay separate when the spacing setting is zero.

The generator uses a separate seed sequence for each resource. It checks the patch and a 120 m access margin against the playable border, water, and an 8° terrain slope limit. The preview reports the number of patches that fit and their estimated total area. At the edge of each patch, the richness decreases. Map generation writes the five stock resource channels after the stock resource pass and checks every changed channel. The runtime keeps all other resource channels at their stock values.

| Offline check | Result |
| --- | --- |
| Repeat seed 1 and change to seed 2 | Both seed 1 resource maps matched byte for byte. Seed 2 changed the layout with the same terrain. |
| Default layout | All five counts were met. Each patch contained 2,617 resource texels and reached peak byte 191. Same-type centers were at least 2 km apart. |
| Availability, richness, area, and spacing | Disabling coal set its channel to zero. The other channels matched. Setting coal to 30% kept its positions and gave peak byte 77. Setting the area to 4 km2 doubled its radius. Setting spacing to 6 km kept its centers at least 6 km apart. |
| Unsuitable terrain | No patches on the flooded or steep reference grid. |
| Seed 1 terrain | The 0.4.1 seed 1 heightmap matched the 0.3.1 reference SHA-256 `821d71f74c4d557b5b208a148c1688cc9663b45bc18d19e3479be26c67774a1b`. |

`./build.cmd` and `.\build\check_deposits.cmd` passed. The expected packed readback checksums for seed 1 are `097df0fa84ba3ace6` for the first resource map and `870e73f2e82f0a25` for the second. The staged DLL in `build/tesmio-seeded-deposits/plugins` matches the build output. Its SHA-256 is `8df9829d503fb399d63be262243a72c2b7061aa514c919722f73f45bf06416b5`.

For the game check, leave **Don't build anything** selected and generate the default map with seed 1. Check the five resource layers and save as **COMRADE Seeded Deposits**. Reload and check the layers again. Then return to the main menu and generate another default map with seed 1. In **Deposits**, set **Resource** to **Coal** and clear **Available** before generation. Check the coal layer, then save as **COMRADE Coal Off**. Read the local log and compare both saved resource maps after the user reports the result.

```powershell
Set-Location 'D:\dev\wrsr-advanced-map-generator'
$runtime = (Resolve-Path '.\build\tesmio-seeded-deposits').Path
$game = 'D:\SteamLibrary\steamapps\common\SovietRepublic\SOVIET64.exe'
& "$runtime\tesmiolauncher.exe" --game $game --dll "$runtime\tesmioloader.dll" --nogui
```

The 0.4.1 log is `build/tesmio-seeded-deposits/step5-0.4.1-game-check.log`. The default generation matched both offline checksums. Both coal-off generations gave `8984d395f8e75025` and `870e73f2e82f0a25`. All three maps passed texture readback and finished loading. The user confirmed the coal-off check and reported that the resource dropdown did not open. The log contains no manifest for either named test save.

### Resource dropdown in 0.4.2

The generator panel now requests focus only when it opens. The dropdown can keep focus until the user makes a selection. `./build.cmd` passed. The offline ImGui test `.\build\check_deposit_dropdown.cmd` replayed the same mouse input for both versions of the focus logic. The previous logic could not select Iron. The new logic selected Iron. The staged DLL in `build/tesmio-deposit-dropdown/plugins` matches the build output. Its SHA-256 is `15fc6792713fefcce842228aef72c5a3fa4d41deb699189efe34726b9368c0cd`.

The user confirmed the controls and the seeded deposit reload. The 0.4.2 log is `build/tesmio-deposit-dropdown/step5-0.4.2-save-reload-check.log`. The game initialized after it loaded `5068 - Coal off` and `25920 - Seeded deposits`. The saved resource maps gave the same packed checksums as the live texture reads.

The `25920 - Seeded deposits` map used seed 1. The test used 100% oil richness, 3.33 km2 oil patch area, 0.13 km oil spacing, and 30% uranium richness. Oil covered 34,900 texels and reached byte 255. Uranium covered 7,851 texels and reached byte 77. The saved map also contained coal, iron, and bauxite. Its checksums were `f68bbd8bc255ace6` and `d1bd05f7f4470a25`. The `5068 - Coal off` map had zero coal texels and nonzero texels for the other four resources. Its checksums were `8984d395f8e75025` and `870e73f2e82f0a25`.

In **Deposits**, select **Iron**, then **Bauxite**, then **Coal** in the **Resource** dropdown. Generate the default map with all five resources available. Check the five minimap layers, then save as **COMRADE Seeded Deposits** and reload. Read the log and saved textures after the user reports the result.

```powershell
Set-Location 'D:\dev\wrsr-advanced-map-generator'
$runtime = (Resolve-Path '.\build\tesmio-deposit-dropdown').Path
$game = 'D:\SteamLibrary\steamapps\common\SovietRepublic\SOVIET64.exe'
& "$runtime\tesmiolauncher.exe" --game $game --dll "$runtime\tesmioloader.dll" --nogui
```

### Seeded gravel in 0.4.3

**Gravel** uses the same availability, richness, area, and spacing controls as other deposits. The default is five patches. The generator rasterizes the patches at the native 2,048 × 2,048 mask size. The stock quarry reads component 2 of this terrain mask. The stock rock brush uses the low byte of the native packed color for that same component. The runtime replaces this byte and checks the complete color value after the write. It keeps the other material bytes. [TesmioLoader terrain mask notes](https://github.com/MaxLegend/TesmioLoader/blob/master/docs/02-findings.md#the-terrain-material-mask)

The installed `GetMaskTexture` export at `C3DDLL64.dll` RVA `0x295A0` reads the mask at terrain offset `0x158`. The installed `EditMask` uses the same texture access functions as the deposit textures. The prior seed 1 save and the stock blank landscape both have 2,048 × 2,048 `mask.dds` files with four 8-bit components. Component 2 is byte 2 in these files.

`./build.cmd` and `.\build\check_deposits.cmd` passed. On the seed 1 reference, the gravel mask had five patches and 52,385 nonzero texels. The five centers reached byte 191. A repeat with seed 1 matched byte for byte, seed 2 changed the layout, and the gravel-off mask contained only zeros. The two resource-map checksums matched 0.4.1. The expected gravel checksum is `8efc3b9e1c510196`.

The staged DLL in `build/tesmio-gravel/plugins` matches the build output. Its SHA-256 is `cca1a10a792b3b3931af59366bde454f959330dd6cede3ed1cee1faf61d51949`. The initial in-game write matched checksum `8efc3b9e1c510196`. The autosave mask had 40,640 nonzero gravel texels, of which 40,220 were outside the plan. All five intended patch centers had gravel value zero. The log and saved mask are `build/tesmio-gravel/step5-0.4.3-game-check.log` and `build/tesmio-gravel/step5-0.4.3-autosave-mask.dds`. The saved mask SHA-256 is `d9d8ab0786939f9a431f877e218b7c46848d64a5e9b5e5060f82948094fb0c55`.

### Gravel write order in 0.4.4

The tree generator at `0x24F1A0` calls `0x24E490`. The call at `0x24EB34` writes to the terrain mask through texture setter slot 23. This runs after the 0.4.3 write at `0x437CF3`. Version 0.4.4 holds the gravel mask until the verified loading pause at `0x437D61`, after the tree and city passes. The five ore textures still use the earlier resource checkpoint. The late write runs once for the new generated map.

`./build.cmd` passed. The offline gravel and ore checksums match 0.4.3. The staged DLL in `build/tesmio-gravel-late/plugins` matches the build output. Its SHA-256 is `de68606c608cff62c4320d61aecdfebc179fc89c132347c651ed345646e211f7`.

The 0.4.4 in-game test used seed 1, gravel area 3.10 km2, spacing 2 km, and richness 75%. The late write and the saved `mask.dds` in `23110 - quarry` gave the same gravel checksum `bbc65f12f9c0e42e`. Each of the five planned patches had 32,505 nonzero texels, and all five centers had byte 191. All gravel texels were inside the five planned patches. The two ore texture checksums matched the seed 1 defaults. The user confirmed that the stock patches were gone and that the generated patches survived reload. The log is `build/tesmio-gravel-late/step5-0.4.4-gravel-reload.log`. The save's mask SHA-256 is `c01017941d6f94f920a3d98d79de73aeda4505261ff817a92189479f82bec193`.

The user checked the quarry preview on the patch and on grass, placed quarries, and confirmed production after reload. The updated log is `build/tesmio-gravel-late/step5-0.4.4-quarry-check.log`. It records successful initialization after `23110 - quarry` loaded and the next autosave. Both saves contain the stock `gravel_mine_big` asset identifier in `buildings_game.bin`.

## Step 6. Per-faction customs controls

Advanced Map Generator 0.5.0. The controls apply to empty default maps. Select **Set customs house counts** to change land customs placement. Each faction accepts 0 to 8 houses of each stock type. The minimum straight-line distance between houses of the same faction is adjustable from 0 to 6 km.

The planner checks sites at 40 m intervals on the stock borders at ±8,000 m. It uses a square around each site to check dry ground, slope, and room for the building and its connections. The half-width is 100 m for road, 140 m for road and rail, and 210 m for large road and rail. Each checked cell must be at least 2 m above water and have a grade of 7% or less. The planner tries the larger types first in seed order. The preview shows the number of sites that this selection pass found. The user must approve a shortage or a faction with no road customs house before launch.

The plugin checks the tool lookup, tool preparation, and four stock border call sites against WRSR 1.1.1.13. On an enabled empty map, it skips the three stock land variants at those call sites and uses the stock placement routine at the planned sites. It checks the building list before startup completes. The log records the requested, planned, and placed counts by faction and type. It gives the coordinates of each missing house and records any extra land houses. The stock air houses stay in the building list.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The staged DLL in `build/tesmio-customs-controls/plugins` matches the build. SHA-256 `652453cb7874dbdf21a745e81c92b49b5b263b923fd90f9dccf4da5a456c3cff`. |
| Planner | Pass | The local check at `build/check_customs.cmd` passed. Seed 1 gave West counts 2, 1, 1 and Soviet counts 1, 0, 1. It checked repeatable sites, a different seed, border sides, angles, 2 km spacing, a faction with zero houses, all counts at zero, wet and steep ground, and a spacing shortage. |
| Native call sites | Pass | The installed executable matched both native function prologues, the four land placement calls, and both loading pauses. |
| Game launch and committed layout | Pass in 0.5.0 | The user confirmed the preview and placement. The loader log shows all six requested land houses, both stock air houses, and zero extra land houses. |
| Land customs operation and reload | Pass in 0.5.0 | The user confirmed that the houses worked and survived save and reload. The loader log records completion of the load of `2401 - COMRADE CUSTOMS`. |
| Foreign electric connections | Fail in 0.5.0 | The user reported that the map had no foreign electric connections. The saved `buildings.bin` contains no `eletric_transformator_customin` entry. |
| Wet border shortage | Pass in 0.5.1 | The user confirmed that a water-only border had no land houses. On a seed 1 map with 46% water and 54% coast coverage, the West requested 5 road, 1 road and rail, and 1 large road and rail. The log shows zero planned and placed for all three types. |
| Zero-count launch | Pass in 0.5.1 | On the same terrain, the Soviet road count of zero gave zero road houses while 4 road and rail houses and 6 large road and rail houses had power connections. With all three Soviet counts at zero, the log shows zero land houses and zero power connections on the map. |

The 0.5.0 log is `build/tesmio-customs-controls/step6-0.5.0-customs-reload.log`.

### Foreign electric connections in 0.5.1

The stock generator uses `eletric_transformator_customin` on all four borders. The installed game files contain one automatic connection size. They also contain a separate import asset and a player-built asset. The stock random map uses the same automatic connection for both factions.

The generator now plans one power site for each land customs house. It uses the stock offset of 10 m inside the border and 90 m along it. It checks a 40 m clearance on each side of the power site for dry ground and grade. The plugin calls the stock border placement helper at `0x4E4C40` after each successful land placement. The log checks the position of each pair and reports missing or extra power connections.

| Check | Result | Evidence |
| --- | --- | --- |
| Stock asset and helper | Pass | WRSR 1.1.1.13 uses the same asset at the four border calls to `0x4E4C40`. The installed executable matches the helper prologue. |
| Planner and build | Pass | `build/check_customs.cmd` checked the power offsets and angles on all four sides and passed the prior planner checks. `build.cmd` passed. The DLL in `build/tesmio-customs-power/plugins` matches the build. SHA-256 `8e2398069157e36667fd4943cf8abf631a6d00faf7314f7ce0aa4c05ca551be5`. |
| Power placement | Pass in 0.5.1 | The seed 1 log shows six land houses and six matching power connections. Four pairs are on the West border and two are on the Soviet border. The check found zero extra houses or power connections. |
| Power connection operation and reload | Pass in 0.5.1 | The user confirmed that each connection worked and stayed beside its house after reload. The loader log records game initialization after generation and again after reload. |

The log is `build/tesmio-customs-power/step6-0.5.1-customs-power-reload.log`. The reload result uses the user's in-game check and the loader log. The test save file was not identified for a separate binary check.

The wet border and zero-count log is `build/tesmio-customs-power/step6-0.5.1-wet-border-zero-count.log`. Both maps completed startup. The checks found zero extra land houses and zero extra power connections.

Use the default settings and seed 1. In the generated map, find the gravel patch about 70% from the left and 58% from the top of the full minimap. This is at mask texel `(1440, 864)`. Move a quarry preview over the patch center and nearby grass. Save as **COMRADE Gravel Check** without building a quarry, then reload and check the patch again. Read the log and saved `mask.dds` after the user reports the result.

```powershell
Set-Location 'D:\dev\wrsr-advanced-map-generator'
$runtime = (Resolve-Path '.\build\tesmio-gravel-late').Path
$game = 'D:\SteamLibrary\steamapps\common\SovietRepublic\SOVIET64.exe'
& "$runtime\tesmiolauncher.exe" --game $game --dll "$runtime\tesmioloader.dll" --nogui
```

## Step 7. Preview layers and measurements

Advanced Map Generator 0.6.0. The preview shows one selected deposit layer at a time. It shows richer parts of each patch in a brighter color. The customs layer marks planned land houses by faction color and by shape for road, road and rail, and large road and rail. With stock placement, the game selects customs sites at launch.

The terrain image, deposit patches, and customs sites use the same map coordinates as generation. Positive X is to the right. Positive Z is up. The line marks the stock playable border at ±8,000 m. The panel shows measured water, coastal border, hill count and slope, selected deposit area and count, and planned customs counts. The game checks the planned customs sites during launch.

The panel keeps one active request and the newest waiting request. A newer request takes priority over an older result. The panel discards results that have different settings and marks the last displayed preview as out of date. Closing the panel discards pending and waiting results. **Preview** uses the small terrain grid and feature plans. **Generate** builds the full map data.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-preview-layers/plugins` matches the build. SHA-256 `64fff43822e1563afebc5e8b31b27fd9ba9f0aecec8b23f19f583984ee6864de`. |
| Projection and richness | Pass | `build/check_preview.cmd` checked the known gravel position, the north and east customs coordinates, and the patch richness at the center and edge. |
| Requests and preview-only output | Pass | The local check held an older request open, submitted two newer requests, and verified that only the last request updated the preview. It checked changed settings, close and reopen, and a queued generation. The preview produced no full-resolution heightmap, resource maps, or gravel mask and did not arm a launch. |
| Generator regression checks | Pass | `build/check_deposits.cmd` and `build/check_customs.cmd` passed. The deposit and gravel checksums and the six-house seed 1 layout match 0.5.1. |
| In-game preview | Pass in 0.6.0 | The user confirmed the layer controls, legend, and alignment with the generated map. The loader log shows repeated previews for seeds 1, 2, and 3. It records no world startup or save during those previews. The local request check covers closing the panel during a pending preview and completion of an older request after a newer one is queued. |
| Preview and generated map | Pass in 0.6.0 | Seed 1 gave 22.0% water, 30.0% coast, five hill regions, and six planned land customs houses. The generation log gave the same terrain measurements. The ore and gravel write checks passed. The game placed six land houses and six power connections and completed startup. |

The in-game log is `build/tesmio-preview-layers/step7-0.6.0-preview-game-check.log`.

## Step 8. Clipboard sharing

Advanced Map Generator 0.7.0. **Copy seed** writes unsigned decimal text. **Paste seed** changes the seed only. **New seed**, **Paste seed**, and **Paste setup** request a new preview.

**Copy setup** writes one line of JSON. The code contains the format `comrade-map`, format version 1, generator version 1, map data `wrsr-1.1.1.13-default-20km`, biome `default`, and the seed as a decimal string. Generator version 1 identifies the terrain, deposit, and customs algorithms. The code contains the terrain controls and the settings for all deposits and both customs factions. It keeps the settings of disabled controls. Game settings and display layers are outside the code.

**Paste setup** checks the entire code before it applies the settings. The panel gives different messages for invalid text, an invalid seed, values outside their limits, incompatible versions, and an unavailable biome.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-clipboard-sharing/plugins` matches the build. SHA-256 `233279fe10c37efcdba11cb50e9687a13a1764cadda909c99a7afb34f03e7e86`. |
| Seed and setup round trip | Pass | `build/check_sharing.cmd` restored the full setup with the maximum 64-bit seed and fractional control values. It gave identical terrain elevations, deposit sites, and customs sites. PowerShell accepted the exported JSON. |
| Validation and preview request | Pass | The local check covered invalid seeds, missing or duplicate fields, values outside their limits, incompatible versions, and an unavailable biome. Failed pastes kept the current settings. A successful seed paste kept all other values. A successful seed or setup paste requested a preview. `build/check_preview.cmd` also passed. |
| Game clipboard and restart | Pass by user check in 0.7.0 | The user confirmed that a seed paste kept the other settings, a setup paste restored the preview and map after restart, and invalid input gave the expected messages without changing the settings. The available loader log shows the original seed and four planned customs houses returning after a preview with a different seed and twelve houses. |

The in-game log is `build/tesmio-clipboard-sharing/step8-0.7.0-clipboard-game-check.log`. It contains the preview checks from the last session. A comparison of both generation runs uses the user's in-game result.

## Step 9. New-game flow and stock biomes

Advanced Map Generator 0.8.0. The panel groups the map controls under **Terrain**, **Deposits**, and **Customs houses**. Select the biome under **Terrain**. After **Generate**, the stock screen names the map icon to select. The stock game applies the gameplay settings and loads the biome materials. The plugin supplies the generated data in memory for empty maps. It writes no temporary map files.

The stock **Random Map Settings** screen has four map icons in this order.

| Biome | Stock landscape | Terrain type |
| --- | --- | ---: |
| Default | `terrainblank` | 0 |
| Desert | `dlc2/terrains_new/terrain_desert` | 1 |
| Jungle | `dlc2/terrains_new/terrain_jungle` | 2 |
| Siberia | `dlc2/terrains_new/terrain_siberia` | 3 |

The stock menu checks access to the three DLC biomes at `0x28127F`. The plugin reads the same value and checks for the installed terrain files. The four paths use the same random generation call at `0x437CB7`. Its terrain conversion uses a 600 m scale and a −120 m offset before it rebuilds terrain collision. The stock `waterriver/script.ini` sets water height to 0 m. The plugin checks the loaded terrain type, scale, offset, and water height before it copies the heightmap. The stock game initializes resource textures before the plugin checks and applies the planned deposits.

The preview uses a land color for each biome. The setup code stores the biome and its map data identifier. Default map codes from 0.7.0 remain valid. The other map data identifiers use `desert`, `jungle`, or `siberia` in place of `default`.

**Cancel generation** discards the result of work in progress. **Cancel launch** discards a prepared map. Both keep the settings for a retry. If the player selects a different biome icon, the game loads that stock map and the plugin shows the reason when the player returns to Random Map Settings. A failed terrain, resource, gravel, or customs check also gives an error there.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-new-game-flow/plugins` matches the build. SHA-256 `819a5e0b19f87f4fb2db4f714c8f0566ac63d0c87adabdb5e38a758df9b88efe`. |
| Stock paths and terrain properties | Pass by file and executable inspection | All four landscape scripts define a 20 km world with the same playable border. The alternate stock scripts select the intended material sets and terrain types. The executable uses one random terrain call for all four paths. |
| Biome selection, cancel, and retry | Pass in local checks | `build/check_launch_flow.cmd` used test game data to verify the DLC gate, terrain checks, stock path match, mismatch error, cancellation, and retry. `build/check_preview.cmd` checked cancellation before launch and a new preview image when only the biome changed. |
| Setup code compatibility | Pass in local checks | `build/check_sharing.cmd` checked the Default setup identifiers, round trips for all three alternate biomes, map data validation, and refusal to apply a setup with a biome that the game did not offer. |
| In-game biome launch | Pass in 0.8.0 | The user confirmed all four biomes. The loader log shows Desert (type 1), Jungle (type 2), and Siberia (type 3) at a 600 m height scale, a −120 m offset, and a 0 m water level. All three applied the generated heightmap, deposits, and gravel and completed startup. The 0.8.0 Default result uses the user's check. |
| Cancel launch and retry | Pass in 0.8.0 | The loader log shows a prepared Jungle map canceled before launch. A later Jungle request applied its generated map and completed startup. |
| Gameplay settings | Start year passed in Step 2 | The 0.8.0 log has no separate result for start year or difficulty. |

The in-game log is `build/tesmio-new-game-flow/step9-0.8.0-biome-game-check.log`.

## Terrain, deposits, and panel improvements

Advanced Map Generator 0.9.0. The panel uses a warm paper background, a red heading, and dark text. The preview shows all six deposit types by default, with a color key beside the map. The player can also select one deposit type or hide deposits. Hover over overlapping patches to see each type and its peak richness.

Generator version 2 makes mountain regions with curved ridges, branches, and changes in height along the ridges. It limits the measured slope. When the full peak height cannot fit at the selected slope, the preview shows the lower result. Deposit patches have seeded outlines. The planner checks the full outline and access space for dry, level ground. The same outlines control the preview and the game textures. The outline area uses the selected patch area.

Setup codes from generator version 1 keep their original terrain and deposits. Select **Use new terrain and deposits** under **Terrain** to update an older setup.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The staged DLL in `build/tesmio-terrain-and-preview/plugins` matches the build. SHA-256 `94c49f20961faf0a4bbaf15cd9c37b629da7fd7a84b435abd5d4821c880bc118`. |
| Mountain and deposit shapes | Pass | `build/check_shapes.cmd` checked seed repeatability, water coverage, slope, deposit area, and agreement between the deposit outline and the texture boundary. The seed 1 inland and coastal maps each gave five regions at 15°. The measured peak rises were 128.7 m and 131.7 m for a 160 m target. |
| Older setups and preview modes | Pass in local checks | The version 1 setup round trip preserved its version. Its two ore checksums and gravel checksum matched the 0.8.0 baseline. The preview check drew all deposits, one type, and no deposits. The deposit, customs, and setup sharing checks passed. |
| Game appearance and placement | Pending | Check the panel, legend, and all-deposits layer in the game. Compare mountain ridges and deposit outlines with a generated map. |

### Preview size and deposit checkboxes in 0.9.1

The preview is up to 410 pixels wide, compared with 320 pixels in 0.9.0. It scales with the screen. The panel grows to fit the preview and the wider map controls.

Each deposit type has a checkbox in the color key. The checkboxes start selected. They control which patches are visible in the preview. Patch counts stay visible for all types.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The staged DLL in `build/tesmio-preview-checkboxes/plugins` matches the build. SHA-256 `c92b2293a30613c086b6b36f437531c4a854eb20a4b8e8926796cb6ecd7bc669`. |
| Deposit visibility | Pass in local check | `build/check_preview.cmd` checked rendering with all types, each type alone, coal and gravel together, and no types. Visibility changes kept the map settings and did not request another generation. |
| In-game layout and controls | Pending | Check the larger panel and preview. Clear and select checkboxes for more than one deposit type. |

### Tabbed workspace in 0.9.2

The **Terrain**, **Deposits**, and **Customs houses** tabs show the controls for one group at a time. The Deposits tab has one row per resource. The Customs houses tab shows both factions in the same table. The map and its visibility controls stay on the screen as the player changes tabs. The map is 560 pixels wide at 1920 × 1080. On smaller screens it scales to fit, and the legend can move below the map.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The staged DLL in `build/tesmio-tabbed-workspace/plugins` matches the build. SHA-256 `0bedc9e1d7fdced464cf72727e310f2dbacbb0dc2e262f2f7b0a32b661ffc7cd`. |
| Tab switching and preview size | Pass in local check | `build/check_preview.cmd` switched through all three tabs. The map drew at 560 pixels without horizontal clipping on each tab at 1920 × 1080. The 1280 × 720 check drew the map at about 425 pixels. Tab changes did not request a generation. |
| In-game layout and controls | Pending | Open all three tabs. Check the map size, the deposit and customs tables, and the preview checkboxes. |

### Fixed panel size in 0.9.3

The generator window keeps the same size and position at a given screen resolution. Tabs, status messages, and preview results scroll inside the window if they need more space.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-fixed-panel/plugins` matches the build. SHA-256 `e18b1bbc30e20458672399f1a0b924357d4197d15650aae796c48c2e8508e2e8`. |
| Window size and position | Pass in local check | `build/check_preview.cmd` compared window bounds with different tabs, status messages, and preview states at 1920 × 1080. The window and preview scaled at 1280 × 720, then kept the same bounds when a message appeared. |
| In-game layout | Pending | Compare the panel bounds before and after a preview and a clipboard message. |

### Deposit counts, Hard Steel, and rerolls in 0.10.0

The **Deposits** tab accepts 0 to 32 patches for each resource. The legend shows the planned count and the requested count. A different color marks a shortage.

**Hard Steel** starts off. Its default minimum gap is 3 km, with a range of 0 to 12 km. When both coal and iron are active, the planner uses the map seed to set a dividing line. It places the full patch bounds on opposite sides of that line with the requested gap between them. A large gap can lower the number of sites that fit.

Each **Reroll** button changes its resource seed and refreshes the preview. The main map seed and the resource seed determine the new patch plan. The other resources, terrain, and customs keep their layouts. This also applies when a player rerolls coal or iron in Hard Steel mode.

Setup format 2 stores the counts, resource seeds, and Hard Steel settings. Format 1 still loads with the original counts, resource seeds of zero, and Hard Steel off.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-deposit-controls/plugins` matches the build. SHA-256 `2fe760011daf23bfb96112baf3427331e2ff2af9dac162fb0064165747cf190b`. |
| Counts, spacing, and rerolls | Pass in local check | `build/check_deposit_controls.cmd` checked changed and zero counts, a spacing shortage, and repeated rerolls of coal, iron, and oil. It checked the gap for every coal and iron pair and confirmed that the other layouts stayed fixed. The seed 1 test requested 7 coal and 4 iron patches. Hard Steel found 5 coal and 4 iron patches, with at least 4.80 km between their bounds. |
| Preview and setup codes | Pass in local checks | `build/check_preview.cmd` selected the Gravel reroll and checked that the preview refreshed. `build/check_sharing.cmd` and the deposit controls check passed for both setup formats. The prior ore and gravel checksums still match when using the original settings. |
| In-game deposit controls | Pending | Change a count, enable Hard Steel, and reroll coal or iron. Compare the preview and generated map, then paste the copied setup and check the same layouts again. |

### Slider contrast in 0.10.1

The normal and active slider handles use lighter colors. The dark value text keeps its contrast when the handle passes behind it.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-slider-contrast/plugins` matches the build. SHA-256 `9184158b9511c9d28333b45e7648a61111e2c4d28fb89c61c81bab3933c5ccf7`. |
| Value text contrast | Pass in local check | The contrast between the enabled value text and the handle is 5.45:1 at rest and 8.86:1 while dragging. |
| In-game readability | Pending | Drag a slider through the center and check that its number stays readable. |

### Advanced deposit controls in 0.10.2

The normal **Deposits** view shows resource availability, count, richness, and **Reroll**. **Advanced** shows the minimum and maximum patch area, spacing, and editable reroll seed for each resource. Closing the advanced controls keeps their values. **Hard Steel** has its own gap control.

The map seed and resource seed give repeatable patch areas within the selected range. Equal limits give patches with the same area. Setup format 3 stores both area limits. When the plugin reads format 1 or 2, it uses the old area for both limits.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-advanced-deposits/plugins` matches the build. SHA-256 `3b58d53f8ff2d8a740e12124c40267a3444768b1ce6d7e0a9859b4fe6646490a`. |
| Patch area and setup codes | Pass in local checks | The range of 0.50 to 2.50 km2 with map seed 1 and coal seed 42 gave five coal patches from 0.88 to 2.45 km2. The plan repeated exactly. Older setup formats loaded, and the default ore and gravel checksums still matched. |
| Normal and advanced views | Pass in local check | `build/check_preview.cmd` checked the advanced table and the normal table, kept the same window bounds, and verified that the settings stayed in place when the advanced table closed. |
| In-game controls | Pending | Set a size range and a reroll seed. Preview, close the advanced view, and check that the preview keeps the selected settings. |

### Hard Steel distribution in 0.10.3

Generator version 3 gives coal and iron several placement areas across the map. It selects these areas from dry land and keeps at least the selected gap between the full patch bounds. A large gap or limited dry land can reduce the number of patches that fit. The placement areas use the map seed and the deposit settings. Each resource seed changes only its own patches.

Older setup codes keep their generator version and layout. Select **Use current generator** on the **Terrain** tab to apply the new placement to an older setup.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-hard-steel/plugins` matches the build. SHA-256 `ebe96f794ab4d3e9b72b6364090438ad96f61e52a264357b997ee80f5aea684e`. |
| Deposit distribution and gap | Pass in local check | `build/check_deposit_controls.cmd` placed 7 coal and 4 iron patches on seed 1 with a 0.50 km gap. No straight line could put all coal centers on one side and all iron centers on the other. Generator version 2 kept the two groups on opposite sides. The smallest measured distance between the new patch bounds was 3.02 km for this setup. The check also measured patch separation and checked independent rerolls across several map seeds and gaps from 0 to 8 km. |
| Preview, setup codes, and default deposits | Pass in local checks | `build/check_preview.cmd`, `build/check_sharing.cmd`, `build/check_deposits.cmd`, and `build/check_shapes.cmd` passed. The default ore and gravel checksums matched the prior build. |
| In-game placement | Pending | Preview seed 1 with 7 coal patches, 4 iron patches, and a 0.50 km gap. Reroll coal and check that iron stays in place. Compare the last preview with the generated map. |

### Mountain deposits in 0.10.4

Generator version 4 permits all deposit types on dry slopes. The patch and its margin must stay on dry land. Hard Steel still gives priority to areas with more gentle ground, and individual coal and iron patches can use slopes. Setups from generator versions 1 to 3 keep their previous slope rule. Select **Use current generator** to apply the new rule to an older setup.

| Check | Result | Evidence |
| --- | --- | --- |
| Hard Steel build loaded | Pass | The loader log in `build/tesmio-hard-steel` reported plugin version 0.10.3. It logged preview completion after the launch. |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-current/plugins` matches the build. SHA-256 `45e203f7c32b2e7c82ec32b1c4d6c28e4c157ec9424a14fc5b19f06c0fdbadb0`. |
| Mountain deposits and water exclusion | Pass in local checks | Seed 1 with 0% water, 12 requested hill regions, 440 m hill height, and a 30° slope limit placed 15 patch centers on slopes above 8°. The 15 patches included all six deposit types. The new planner met the default counts on a continuous dry slope, including coal and iron with a 0.50 km Hard Steel gap. It placed no patches on a flooded map. Version 3 kept the former result on the continuous slope. |
| Deposit controls, preview, and setup codes | Pass in local checks | The 0.50 km gap test kept 7 coal and 4 iron patches mixed on seed 1. Gap and reroll checks passed. The preview, setup sharing, and shape checks passed. |
| In-game mountain deposits | Pending | Compare the preview and generated map with the mountain settings above. Use the resource overlays to check coal and gravel on the slopes. |

### Deposit defaults in 0.10.5

| Resource | Minimum area (km²) | Maximum area (km²) | Minimum spacing (km) |
| --- | --- | --- | --- |
| Coal, iron, bauxite, and gravel | 0.25 | 0.50 | 0.50 |
| Uranium | 0.25 | 0.30 | 2.00 |
| Oil | 0.35 | 0.70 | 0.50 |

Setup codes use the area and spacing they contain. The new defaults apply to a fresh setup.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-current/plugins` matches the build. SHA-256 `78be1e4d242d63936345159788f85a0e7a59b8ba4fdad77225b5a4e67b063a02`. |
| Deposit defaults and generation | Pass in local checks | `build/check_deposits.cmd` checked the six default rows and all 25 default patches on seed 1. Deposit controls, preview, setup sharing, and shape checks passed. The legacy shapes check used the former explicit settings and gave the same ore and gravel checksums. |
| In-game defaults | Pending | Start a fresh setup, select **Deposits**, and enable **Advanced**. Compare the area and spacing values with the table above. |

### Customs preview legend in 0.10.6

The preview legend shows the customs markers, planned and requested counts by type and faction, and any missing road access. It also shows when the game selects stock sites. The checkbox controls map markers. The counts remain visible when the checkbox is clear.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-current/plugins` matches the build. SHA-256 `9f6c72c34d9333abc37cfd53985ddd8dd291289d02030108b716c828222b16d0`. |
| Legend position and customs layout | Pass in local checks | `build/check_preview.cmd` located the faction counts to the right of the map at 1920 × 1080 and 1280 × 720. It located the counts below the map at 900 × 1080 after scrolling. Clearing the marker checkbox kept the counts visible. `build/check_customs.cmd` passed. |
| In-game legend | Pending | Enable custom counts and select **Preview**. Check the markers and counts in the legend beside the map. |

### Preview text cleanup in 0.10.7

The user marked five blocks for removal. They contain the new seed confirmation, deposit richness note, customs launch note, Hard Steel gap note, and terrain summary below the map. Preview status and warnings remain visible when applicable.

| Check | Result | Evidence |
| --- | --- | --- |
| In-game legend in 0.10.6 | Pass | The user screenshot shows the customs symbols and counts beside the map. The loader log reports plugin version 0.10.6 and a preview with 16 planned customs houses. |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The game held the DLL in `build/tesmio-current` open, so the updated DLL was staged in `build/tesmio-ui-cleanup/plugins`. Both build and staged DLL have SHA-256 `d37b0318f5dd1f4b64dada5d7ccaca6d3916e5545c09a0d048e32437b6af51e4`. |
| Preview and seed controls | Pass in local checks | The preview check captured rendered text and checked the map and legend positions. The sharing check confirmed that **New seed** changes the seed and refreshes the preview without a confirmation message. |
| In-game text cleanup | Pending | Select **New seed**, open **Deposits**, enable **Hard Steel**, and preview with custom customs counts. Check the five marked areas from the user screenshot. |

### Random map and deposit seeds in 0.10.8

The first panel open in a game session selects a random map seed and six random deposit seeds. Reopening the panel keeps these values. **New seed**, a different pasted seed, and a valid edit that changes the map seed also select new seeds for all deposits. **Paste setup** restores the seeds in the setup code.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-ui-cleanup/plugins` matches the build. SHA-256 `38a1d856d88cb7fa5f03de0946da7b5ace0f918d299bd67b9e1774c9adbdb55b`. |
| Seed controls and preview | Pass in local checks | The sharing check verified first open, reopen, **New seed**, changed and repeated pasted seeds, a typed edit, and restoration from a setup code. It checked all six deposit seeds and the other deposit settings. The preview layout and queue checks passed. |
| In-game seeds | Pending | Open the panel, then check **Deposits** → **Advanced**. Select **New seed** and check that the map seed and all six deposit seeds change. |

### Customs defaults and tooltip in 0.10.9

On first open, the panel enables **Set customs house counts** if the game build supports it. The initial map seed selects zero to two houses per type with at least one house per faction. The counts remain editable. The preview tooltip shows the faction, house type, and position.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-ui-cleanup/plugins` matches the build. SHA-256 `b57ed8b01800d9a38d552efba8225338aee47c3a1e29ad62b53ba429409c6de2`. |
| Customs defaults, tooltip, and planning | Pass in local checks | The sharing check verified the first panel open, count limits and variation over 256 seeds, and retention on reopen. The preview check captured the tooltip text. The customs planner check passed. |
| In-game customs defaults and tooltip | Pending | Open the panel and check **Set customs house counts**. Select **Preview** and hover over a customs marker. |

### Automatic preview in 0.10.10

The panel requests a preview on open and after a valid map setting changes. It waits for a slider release or the end of a text edit. The **Preview** button can still request a refresh. Requests use a copy of the settings and obsolete results stay out of the preview.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-ui-cleanup/plugins` matches the build. SHA-256 `5ba70f951c6db28e60dc3f744a52d7c100f930827610ddb4a4880e77b96c22c1`. |
| Automatic preview and slider release | Pass in local checks | The preview check moved the gravel count slider through two positions while held. It saw no request during the drag and one preview after release. It also checked automatic preview on open, deposit toggle and reroll, window layout, and request replacement. The setup sharing check passed. |
| In-game automatic preview | Pending | Open the panel. Drag a slider and hold it, then release it. Check the map before and after release. Change a checkbox and check that the map refreshes. |

### Preview controls in 0.10.11

The preview refreshes automatically. The panel no longer shows a preview button or a progress message for preview work. It still shows progress during full map generation.

| Check | Result | Evidence |
| --- | --- | --- |
| Automatic preview in 0.10.10 | Pass for refresh | The user observed repeated previews and the brief status message. The loader log reports version 0.10.10 and completed previews. Slider release timing was checked locally. |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-auto-preview/plugins` matches the build. SHA-256 `c7541318f90cf9489448cf4219af265d23bbc6a5f472e9c8888ba323295f6887`. The previous launcher DLL was in use. |
| Preview controls and slider release | Pass in local checks | The preview check captured panel text while a preview request was in progress. It verified removal of the button and status text, automatic refresh, and the slider release rule. The setup sharing check passed. |
| In-game preview controls | Pending | Change a map setting and check that the preview refreshes and **Back** stays in place. |

### Preview message in 0.10.12

The panel omits the message “Preview is out of date.”

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-auto-preview/plugins` matches the build. SHA-256 `c664916d99e6e9cf37b6d5683fda360dd27bbfdc6f76b0f740b6423c549f52e6`. |
| Preview text and automatic refresh | Pass in local check | `build/check_preview.cmd` checked the panel text during a slider drag and during a pending preview. Automatic refresh after release passed. |
| In-game preview message | Pending | Drag and release a slider. Check that the preview refreshes and the message stays absent. |

### Terrain warning icon in 0.10.13

An amber triangle below the preview marks missed terrain targets. Its tooltip lists the requested and preview values for each missed target. The check covers water coverage, coastal border, and hill regions.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-auto-preview/plugins` matches the build. SHA-256 `52e98fab907c54ea109a3d414d7c5258249fec403d3ef1328a5f8845bcdb5766`. |
| Icon and tooltip | Pass in local check | `build/check_preview.cmd` checked the icon with missed targets, each tooltip row on hover, omission of a met target, and absence of the icon when all targets were met. |
| In-game warning | Pending | Request 100% water and 12 hill regions. Hover over the warning triangle below the preview. |

### Deposit area limits in 0.10.14

Both deposit area controls accept 0.05 to 2.00 km². The minimum cannot exceed the maximum. When a pasted setup uses an area above 2.00 km² within the former range, the panel reduces that value to 2.00 km² and shows a message.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-auto-preview/plugins` matches the build. SHA-256 `57ceb38025ef941c51dd6f49148afd4ae5b121149459bc0d73df6ee0388f0aae`. |
| Area limits, setup codes, and preview | Pass in local checks | The deposit check generated patches at both endpoints and rejected values outside the new limits. The setup sharing check preserved both endpoints and verified the reduction and message for older codes. The deposit controls and preview checks passed. |
| In-game area controls | Pending | Open **Deposits** and enable **Advanced**. Check the lower and upper ends of both area sliders. |

### Playable water coverage in 0.10.15

The water target uses the area inside the playable border at ±8 km. The **Playable water (%)** slider shows the preview estimate on hover.

| Check | Result | Evidence |
| --- | --- | --- |
| Heightmap water coverage | Pass in local check | `build/check_water_coverage.cmd` measured the generated 2048 × 2048 heightmap inside the playable border and across the full map. The latest logged seed `6350464680973359722` gave 18.04% inside the border and 11.58% across the full map at the 18% inland target. At 22% water and 30% coast, it gave 21.98% inside and 25.67% across the full map. All eight checked heightmaps were within 0.23 percentage points of the playable target. |
| Windows x64 build and preview | Pass | `build.cmd` and the local preview check passed. The DLL in `build/tesmio-playable-water/plugins` matches the build. SHA-256 `27010464758149fca6edb520703c729a45e7df15952936a21630a81196b67c23`. |
| In-game control | Pending | Open the terrain tab and hover over **Playable water (%)** after the preview appears. |

### Playable area checks in 0.10.16

The water slider uses its original label, **Water coverage (%)**.

| Check | Result | Evidence |
| --- | --- | --- |
| Playable area | Pass in local check | Eight heightmaps met the water target within 0.23 percentage points. The check also verified the coast target on the playable perimeter, hill changes and deposit bounds inside the playable area, and customs house positions on its border. |
| Windows x64 build and preview | Pass | `build.cmd` and the local preview check passed. The DLL in `build/tesmio-playable-water/plugins` matches the build. SHA-256 `3cc3ae6ee0e65798200e55891b06be3577e41832d672eef15b2a4b93b09eb09a`. |
| In-game label | Pending | Open **Terrain** and check the **Water coverage (%)** label. |

### Smaller default deposits in 0.10.17

All six deposit types start with a minimum area of 0.10 km² and a maximum area of 0.25 km² in a new setup, including oil and uranium.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-smaller-deposits/plugins` matches the build. SHA-256 `e554ccf35bbc51629c42e38f704128f15750fa3d28b2b4c6ae633b46261e49ce`. |
| Deposit defaults | Pass in local checks | The deposit check verified the area and spacing defaults and measured all 25 patches for seed 1. The preview and setup sharing checks passed. |
| In-game defaults | Pending | Open a new setup and check **Min area** and **Max area** under **Deposits** → **Advanced**. |

### Deposit border distance in 0.10.18

Each resource has a **Border** slider under **Advanced**. It sets a minimum distance of 0 to 8 km between a patch edge and the playable border. The planner uses a bound that contains the entire patch. A value of 0 uses the existing placement margin. The seed column is labeled **Seed**.

Setup format 4 stores the distance for each resource. Formats 1 to 3 use a distance of 0 km.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-smaller-deposits/plugins` matches the build. SHA-256 `a60dd2c8148cc4dbbeb6a3c37a4d9bc6281720606972c90ebee93dcb1ada3a99`. |
| Placement and setup codes | Pass in local checks | The deposit control check verified a 2.50 km coal distance, a separate 1.50 km iron distance with Hard Steel, and the shortage at 8 km. The shape and setup sharing checks passed. |
| Advanced preview control | Pass in local check | The preview check changed the gravel border distance and verified that the new preview used it after slider release. |
| In-game control | Pending | Open **Deposits** → **Advanced**, set one resource's **Border** to 2.50 km, and check its patches after the preview refreshes. |

### Customs warning tooltip in 0.10.19

The warning triangle below the preview also shows customs shortages and names the factions without road access. The **Generate** controls use the same approval rules.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-smaller-deposits/plugins` matches the build. SHA-256 `1469ca061836f27d172c39b16be51852d7a56c59c0861a7c5fd1b9dbb4bc7599`. |
| Warning icon and customs planner | Pass in local checks | The preview check verified customs warnings when all terrain targets were met. It checked a shortage, a faction without road access, and a plan with no warnings. The customs planner check passed. |
| In-game warning | Pending | Enable customs counts and set water coverage and coastal border to 100%. Hover over the warning triangle. |

### Landscape presets in 0.11.0

The **Landscape** control offers **Classic**, **Mainland**, **Split mainland**, and **Archipelago**. A preset selection sets starting water and coastal values. Both sliders remain editable. The new generator reserves water channels and land regions before it applies those targets. When a channel needs more water or coast than the player requests, the preview warning shows the difference.

Setup format 5 stores the landscape. Formats 1 to 4 use **Classic** and keep their generator version.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-landscapes/plugins` matches the build. SHA-256 `d853aaaf2dd4c5cb435ac32521898477c513d848b62293d5dc61d102b0552d50`. |
| Landscapes and coastal targets | Pass in local check | `build/check_landmasses.cmd` checked nine combinations with 64 seeds each. At the starting settings, the three new presets gave one, two, and five connected land regions of at least 5 km², respectively, for every tested seed. For seed 1, the exported heightmaps gave 25.02%, 40.05%, and 64.99% water inside the playable border. The split and archipelago shapes kept their channels with 0% requested water and coast. |
| Compatibility and preview | Pass in local checks | Setup sharing preserved the landscape and loaded older setup formats as Classic. The preview, deposit controls, and legacy shape checks passed. |
| In-game landscapes | Pending | Select **Split mainland** and **Archipelago** on **Terrain** without changing the seed. Compare the shapes. Change **Coastal border** and check the preview. Generate one map and compare it with the preview. |

### Landscape detail and coastal connections in 0.11.1

Generator version 6 creates 10 to 14 island regions, varies their sizes, and adds smaller features to their shorelines. **Split mainland** uses a wider strait that changes course and width. The coast now influences the land inside the playable border. The terrain outside the playable border follows the shape of the coast at that border.

| Check | Result | Evidence |
| --- | --- | --- |
| In-game landscapes in 0.11.0 | Pass for preview and map preparation | The loader log shows the three landscape presets, coast changes, and map preparation for **Split mainland** and **Mainland**. The user screenshot shows the narrow connection in the **Mainland** preview. |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-landscape-detail/plugins` matches the build. SHA-256 `588b19662d3543e11aa4fb661b552b0d14ba082433c7e507bd5b7423119378f9`. |
| Landscape shapes and target percentages | Pass in local checks | On 64 seeds, **Archipelago** gave 10 to 14 connected landmasses at 65% water with either 75% or 100% coast, counting landmasses of at least 0.8 km². The smallest measured protected strait width was 1.64 km. The tested starting settings and the 25% water, 73% coast case met both targets within 0.5 percentage points on all 64 seeds. |
| Reported seed and older setups | Pass in local checks | On seed `7601397895824282838`, the dry border spans with a continuous 547 m dry approach increased from 4.2% to 100% in the test with 25% water and 73% coast. The version 5 terrain checksum matched the 0.11.0 source over 72 layouts. The setup sharing and preview checks passed. |
| In-game landscape detail | Pending | Use the screenshot seed and compare the three updated presets. Check **Mainland** with 25% water and 73% coastal border. |

### Archipelago variety in 0.11.2

Generator version 7 selects 7 to 20 land regions for **Archipelago**. The seed changes the positions of the land regions and the widths of the protected channels. Maps with fewer islands can have wider channels. Setup codes retain the selected generator version.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-island-variety/plugins` matches the build. SHA-256 `1dc0f0325b63af8d5aa385f2ffe05194a93182c7eba72563b5a0fa9a0d564fa7`. |
| Island counts and channel widths | Pass in local checks | At 65% water with 75% or 100% coast and at the user's 78% water with 97% coast, 64 seeds gave 7 to 20 landmasses of at least 0.8 km². All tested water and coast targets were within 0.5 percentage points. At 78% water and 97% coast, the median distance from an island to its nearest neighboring shore rose from 0.61 km to 1.09 km. |
| Compatibility and preview | Pass in local checks | The terrain checksums matched the prior source for 144 version 5 and 6 layouts. The preview and setup sharing checks passed. |
| In-game island variety | Pending | Set **Archipelago** to 78% water and 97% coast. Select **New seed** several times and compare island counts and channel widths. |

### Beach slope in 0.12.0

The **Beach slope** control applies to coastlines and lake shores, above and below the waterline. **Fixed** uses one angle and defaults to the previous slope of 2.93 degrees. **Varied** uses the map seed to change the slope along the shore. It starts with a range of 1 to 37 degrees. All angle controls accept 0.50 to 40 degrees.

Setup format 6 stores the mode and angles. Older setup codes use the previous fixed slope.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-beach-slopes/plugins` matches the build. SHA-256 `a2193486f8bad194d506414858f28ca7c31f71a867422bbb68cac60db99b5ab4`. |
| Slope and water coverage | Pass in local checks | `build/check_beach.cmd` checked 12 layouts across all four landscapes. The 5 degree fixed slope matched the measured shoreline angles. The varied slope repeated with the same seed, stayed within the selected range, and gave measured slopes below 5 and above 25 degrees in every tested layout. Exported water coverage changed by less than 0.05 percentage points from the preview grid measurement. |
| Compatibility and preview | Pass in local checks | The default terrain checksum matched the prior source across 216 layouts. The setup sharing, deposit controls, and preview checks passed. |
| In-game slope control | Pending | Compare **Fixed** at 5 degrees with **Varied** at 1 to 37 degrees on the same seed. Generate a map and inspect shallow and steep sections of the shore. |

### Deposit randomization in 0.12.1

**Randomize** changes the deposit counts, area ranges, spacing, richness, seeds, and availability. It also changes the Hard Steel switch and gap. Each resource has an 85% chance to be enabled, and Hard Steel has a 25% chance to be enabled. The button favors low counts, areas, and distances, and gives each richness value from 0% to 100% the same probability. It keeps the border distances.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-deposit-randomize/plugins` matches the build. SHA-256 `2efdecf0ef1b2c48e1611951b9174c7d04ab94b669848a2bed7fab1224d19967`. |
| Random values and preview | Pass in local checks | The preview check sampled 24,576 resource rolls and kept all border distances. Counts were 10 or lower in 75.4% of rolls, spacing was 2 km or lower in 76.4%, and mean richness was 50.4%. The button produced one preview refresh. Setup sharing and deposit controls passed. |
| In-game randomization | Pending | Set a resource's **Border** to a nonzero value in **Deposits** → **Advanced**. Select **Randomize** and check that the border value stays in place. |

### Deposit density in 0.13.0

Each resource has a **Density** control. At 100%, the full patch uses the selected richness. Lower values give more variation within the patch. The maximum stays at the selected richness. The map and resource seeds give a repeatable pattern. **Randomize** includes density.

New setups start at 100% density. Setup format 7 stores density. Older setup codes retain their original edge falloff until a density is selected. The panel shows **Classic** for that falloff.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-deposit-density/plugins` matches the build. SHA-256 `7a3e6b3501c7cbd463f257fbba1289941d1930bc29274332496a17be83dd5d13`. |
| Resource and gravel textures | Pass in local check | `build/check_density.cmd` checked all six resources at 100%, 45%, and 0% density. At 75% richness, every sample inside the 100% patches was byte 191. At 0% density, each resource had at least 183 distinct values from byte 1 through 191. Patch positions and footprints stayed the same, and the previous texture checksums matched in Classic mode. |
| Preview and sharing | Pass in local checks | The preview check changed density and verified the refresh after slider release. The setup sharing and deposit controls checks passed. |
| In-game deposit density | Pending | Keep richness at 75%, then compare the same resource at 100% and 20% density. Generate one map and compare the richness at several points within a patch. |

### Rounded archipelago shorelines in 0.13.1

Generator version 8 varies the island outlines, orientations, and proportions. It rounds corners near adjoining channels and preserves the protected water between islands. Older setup codes keep their generator version.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-rounded-islands/plugins` matches the build. SHA-256 `603b78560a1387267b508fd09da6ff92ce52c49da77aa6cc6bde884075c81fc7`. |
| Island shapes and coverage | Pass in local checks | The before and after shorelines for seed `15021015913327580790` showed rounder corners at 71% water and 82% coast. The 64-seed check at those settings kept 7 to 20 landmasses of at least 0.8 km² and met both targets within 0.5 percentage points. The other archipelago cases also passed. |
| Compatibility and preview | Pass in local checks | The terrain checksums matched the previous source across 216 version 5 to 7 layouts. The setup sharing and preview checks passed. |
| In-game island shapes | Pending | Use **Archipelago**, seed `15021015913327580790`, 71% water, and 82% coast. Compare the outlines with the earlier build. |

### Deposit randomization and control limits in 0.13.2

**Randomize** keeps each resource checkbox and border distance. Deposit counts accept 1 to 20. Fixed and varied beach angle controls accept 5 to 45 degrees. New setups start at a fixed angle of 5 degrees.

When a player pastes an older setup, the panel raises beach angles below 5 degrees to 5 and reduces counts above 20 to 20. It converts a count of zero to an unchecked resource with a count of one. The panel shows a message when it adjusts a value.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-settings-limits/plugins` matches the build. SHA-256 `fcb02f7e8ccca34644fbbc6ddf612c3bf0973eb3f5dc4bab9a58e812772c04cb`. |
| Deposit randomization and counts | Pass in local checks | Setup sharing, deposit control, and preview checks passed. The 128-seed check kept all six checkbox states and border distances and included both count limits. The checks also covered setup import and resource generation with an unchecked resource. |
| Beach angle limits | Pass in local checks | The beach check tested fixed and varied angles at the new limits across 12 layouts. The 5 degree fixed setting measured 5 degrees. The 45 degree fixed setting measured approximately 42.39 degrees across the waterline because of the land and seabed height limits. |
| In-game controls | Pending | Clear a resource checkbox and select **Randomize**. Check that the checkbox stays clear. Check both count limits under **Deposits** and the angle limits in both modes under **Terrain**. |

### Deposit preview refresh and seeds in 0.13.3

Wait for a settings control to complete an edit before starting a new preview. A control outside the settings group does not delay the request. The latest requested preview can finish while the player makes another edit. **Reroll** selects a new random seed for one resource. The preview log records changes to resource settings.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-deposit-preview/plugins` matches the build. SHA-256 `db4a31cddb35b97c90ed8b0ce95b12362769655b1b43eb61f915dec0ba4f41dc`. |
| Preview refresh and seed | Pass in local checks | `build/check_preview.cmd` checked the preview after count, density, and border sliders were released. It also checked checkbox changes, **Randomize**, and **Reroll**. A committed change refreshed the preview with another control active. The reroll changed only the selected resource seed. Setup sharing and deposit control checks also passed. |
| In-game deposit preview | Pass in log | The `build/tesmio-deposit-preview/tesmioloader.log` file for build 0.13.3 recorded Uranium preview updates for count, richness, density, and repeated rerolls. The resource seed changed on each reroll. |

### Deposit reroll tooltip in 0.13.4

The **Reroll** buttons have no tooltip. To see a resource seed, open **Deposits** and select **Advanced**.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and preview | Pass | `build.cmd` and `build/check_preview.cmd` passed. The DLL in `build/tesmio-reroll-tooltip/plugins` matches the build. SHA-256 `19ed7bd79d21faccc405c0aa70280e7f9d3a64a067b193323ea3babfb74d9f35`. |
| In-game tooltip | Pending | Hold the cursor over a **Reroll** button in **Deposits**. Check that no tooltip appears. |

### Archipelago controls in 0.14.0

**Archipelago** has controls for island count, maximum island area, and minimum water gap. Set an individual control to zero to use **Auto**. The preview counts connected land inside the playable border and ignores fragments smaller than four terrain cells. The warning icon shows a difference between the requested island count and the result. It also shows water or coastal border targets that are out of range. Setup format 8 stores the island settings. A setup from an earlier generator can use the controls after the player selects **Use current generator**.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed. The DLL in `build/tesmio-island-controls/plugins` matches the build. SHA-256 `8cb744e118bbdcf8bf5af51bb3ab6ed9c13c447a56f9c8a787864636cd5049af`. |
| Island count, area, and gap | Pass in local checks | The landscape check tested 1, 4, 12, 24, and 32 islands at a 4 km² cap and 0.50 km gap across 16 offshore seeds. All 80 layouts met the count and cap and kept the gap. The 1.80 km gap check measured at least 2.10 km between dry samples. All 16 seeds at the preset coast met the test target of 12 islands. Smaller area limits increased water coverage in the test. |
| Preview, sharing, and compatibility | Pass in local checks | The preview showed the controls for Archipelago and applied a 12-island setup. Setup sharing preserved the three values and read the previous format. Terrain checksums for 360 earlier layouts matched the previous build. The 16 Auto layouts in the offshore check matched generator 8. |
| In-game island controls | Pending | In **Terrain**, select **Archipelago**. Compare 8 and 16 islands with a 4 km² area limit and 0.50 km gap. Then change the gap and area limit and check the preview and its warning icon. |

### New landscape presets in 0.15.0

Generator version 10 adds **Peninsula**, **Atoll**, **Fjord**, **Isthmus**, **River delta**, and **Rivers**. The seed controls the outline. Fjords and rivers reserve connected water channels. Atoll reserves its inner lagoon. The water target accounts for reserved water. Older generator versions keep their existing landscape behavior. Selecting a new landscape sets generator version 10 and applies that preset's starting water and coastal border values.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed with MSVC x64. The final build completed all 5 incremental actions with no compiler warnings. The DLL in `build/tesmio-landscape-presets/plugins` matches the build. SHA-256 `6e35cafe7bf6e0e3a1366ad7fc5c7745040f83a0ab120739c18fe02abf0324bf`. |
| Seeded shape and water coverage checks | Pending | Check each new preset across several seeds. Confirm its intended shape and compare preview water and coastal border values with the selected targets. |
| Setup sharing | Pending | Copy and paste one setup for each new preset. Confirm that the landscape name and generator version stay the same. |
| In-game landscape generation | Pending | Use the launch instructions below. Select and generate each new preset, then inspect the map shape, channels, and lagoon. |

### Deposit randomize spacing

**Randomize** keeps each resource's patch spacing and the Hard Steel spacing. It continues to randomize counts, areas, richness, density, seeds, availability, and the Hard Steel switch.

| Check | Result | Evidence |
| --- | --- | --- |
| Source change | Pass | `RandomizedDeposits` no longer assigns resource patch spacing or Hard Steel spacing. |
| Windows x64 Release build | Pass | On 2026-11-20, `build.cmd` configured the project and Ninja reported that the build was up to date. |
| In-game control | Pending | Set different spacing values for several resources and Hard Steel, select **Randomize**, and confirm all spacing values stay the same. |

### Minimum island area in 0.15.1

**Min island area** accepts 0.1 to 64 km² and starts at **Auto**. The generator grows islands to the selected minimum where space permits. It removes smaller land areas and reports omitted islands in the warning tooltip. A larger minimum can reduce water coverage. When the minimum and maximum share a grid interval, the result can be up to one terrain cell below the minimum. Setup format 9 stores the minimum. Previous setup formats use Auto.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | `build.cmd` passed on a copy of the staged source. The DLL in `build/tesmio-min-island-area/plugins` matches the build. SHA-256 `5b04bea727261878b161ad233cf81a7d7d89aab00b461704920e9740e28520c8`. |
| Minimum, maximum, and crowded layouts | Pass in local checks | `build/check_landscape_detail.cmd minimum` checked 16 seeds. Each 12-island test met the 3.5 to 5.0 km² range. Equal limits passed within one terrain cell. The crowded cases omitted 221 undersized islands. Auto matched generator version 10. |
| Preview and sharing | Pass in local checks | The preview showed the minimum area control and applied it. Setup sharing preserved it, opened older codes, and rejected a minimum above the maximum. |
| In-game area control | Pass in log | The 0.15.1 log in `build/tesmio-min-island-area` recorded changes to the minimum and maximum. Increasing the minimum reduced the island count when smaller islands could not fit. |

### Island area limit in 0.15.2

The maximum manual island area is 6 km². The minimum area control has the same upper limit. Pasted setup codes with valid older area values above 6 km² are adjusted to the new limit. **Auto** uses the existing growth rules.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | The build from staged source passed. The DLL in `build/tesmio-island-area-cap/plugins` matches the build. SHA-256 `ec20ca23c65869c1d461387b3dce0d8007d299f345fbfa0fbad83202a24945d8`. |
| Area limit, preview, and setup import | Pass in local checks | The landscape check verified the 6 km² cap across 16 crowded layouts. Preview and sharing checks passed. Import adjusted older maximum and minimum values to 6 km² and kept an Auto maximum when it was set. |
| In-game control range | Pending | In **Terrain → Archipelago**, move both area sliders to the right. Check that they stop at 6.0 km². |

### Borders by landscape in 0.16.0

Generator version 12 gives each landscape its own approach to the playable border. Archipelago has a count of islands with land access. It defaults to two. The generator selects eligible islands, joins them to the boundary, and keeps the other islands offshore. It reports a connection shortage in the warning tooltip. River Delta has opposite sea and land edges and shores along the two flanks. Classic keeps its coastal border slider. Earlier generator versions keep their previous layouts.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | The build from staged source passed. The DLL in `build/tesmio-landscape-borders/plugins` matches the build. SHA-256 `10c2fe276e9cf9a55435b10bc2f94155083b96834e26a9f67b6511f819e0f8c1`. |
| Shape and water coverage | Pass in local checks | The border check used 32 seeds for each of the nine shaped presets. The border shapes and default water targets passed. Test layouts for 0, 1, 3, and 6 island connections matched all 32 seeds for each count and stayed within the 5 km² island cap. Reviewed the final terrain images for all nine presets. |
| Preview, sharing, and compatibility | Pass in local checks | Preview and setup sharing checks passed. The terrain checksums matched across 792 layouts in generator versions 1 to 11. Both checksums were `2ba14f85e2aa8997`. |
| In-game border shapes | Pending | Compare zero and three land connections on the same Archipelago seed. Check River Delta for opposite sea and land edges with transitions along the flanks. |

### Landscape shape controls in 0.17.0

Generator 13 aligns the Mainland, Split Mainland, and Peninsula land shapes with their border approaches. Connected Archipelago islands grow closer to the playable edge and use wider approaches. The current generator does not use the retired island area controls. Atoll supports zero to four land bridges. River Delta begins at the land edge and supports one to six arms. Rivers supports one to eight seeded paths with different directions. The paths can cross. Setup format 11 stores these controls. Earlier setups retain their generator version.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | The build from staged source passed. The DLL in `build/tesmio-landscape-shapes/plugins` matches the build. SHA-256 `26bf6621b0ea05c3f71f42fc03d409a4abc6112fc010ed500be774befbfd9a5a`. |
| Mainland connections and peninsula shape | Pass in local checks | Used reported seeds `9690176138721174259` and `11782734344554235044` from 42% to 84% water. Across Mainland, Split Mainland, and Peninsula, no detached body larger than two terrain cells remained after a three-cell shoreline inset. The water targets matched. |
| Island and river controls | Pass in local checks | Tested 20 seeds. Atoll met all bridge counts from zero to four. Archipelago met the three-connection target on all seeds. River Delta had a land-edge inlet and a sea edge for the tested arm counts of one, three, and six. Eight rivers gave at least eight border mouths on all seeds. |
| Preview, sharing, and compatibility | Pass in local checks | Preview and setup sharing checks passed. They checked the new controls, removal of the old area controls, and setup code validation. Terrain checksums matched the previous source across 972 layouts for generator versions 1 to 12. |
| In-game landscape checks | Pending | Compare the reported Mainland and Peninsula seeds. Check Archipelago access, Atoll bridge counts, Delta arms and inlet, and Rivers count on one seed each. |

### Continuous shorelines and river lakes in 0.18.0

Generator 14 uses one shoreline profile from the main landmass to the edge in Mainland and Split Mainland. A connected Archipelago island grows from a border span sized to the island area. Fjord varies its inlet count, widths, depths, curves, and branches. River Delta varies its forks and arms. In Rivers, **Water coverage (%)** sets inland lake area. The river network and its openings depend on the seed and river count.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | The build from staged source passed. The DLL in `build/tesmio-natural-shores/plugins` matches the build. SHA-256 `a11b2d183bf0433f1b9bab6fdbad4a341fa97039fe891b39b33c121086a630a5`. |
| Reported shorelines | Pass in local checks | Tested Mainland seed `10628818704563985609` at 56% water and Split Mainland and Archipelago seed `10099694232085792949` at 40% and 81% water. The border and inland shoreline widths differed by at most four terrain cells. The one-island connection increased from 17 to 163 cells at the edge. The offshore check kept land out of the map margin on 16 seeds. |
| Fjord, River Delta, and Rivers | Pass in local checks | Tested 16 seeds and inspected the terrain images. The fjord and delta water targets matched. Rivers used the same border openings with 0%, 22%, and 100% lake targets. The 22% target matched and all added water stayed inland. |
| Preview, sharing, and compatibility | Pass in local checks | Preview and setup sharing checks passed. Terrain checksums matched the previous source across 1,152 layouts for generator versions 1 to 13. |
| In-game shoreline and lake checks | Pending | Compare the screenshot settings. In Rivers, change water coverage from 0% to 22% on the same seed and check the river mouths. |

### Shoreline corners, Isthmus, and rivers in 0.18.1

Generator 15 continues land into the map margin only where the land reaches the playable border. The four exterior corners stay water in Mainland, Split Mainland, and Archipelago. Archipelago rounds island shores near corners. Isthmus uses a continuous strip with a curved centre and consistent width. In Rivers, added lake water can join the river network.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and staged DLL | Pass | The build from staged source passed. SHA-256 `46202967613087c3832bf44cf09a4e2776f98962e60e0b7d5a3affe5864b29b7` matches the DLL in `build/tesmio-corner-profiles/plugins`. |
| Reported corner shapes | Pass in local checks | The Mainland, Split Mainland, and Archipelago screenshot seeds produced 1,260, 2,520, and 429 unconnected exterior land cells before the fix. All three produced zero after it. The Archipelago layout kept 14 islands and six border connections. Another 60 layouts at 30% water passed the exterior check. |
| Isthmus and river lakes | Pass in local checks | The reported Isthmus seed at 62% water measured 70 to 82 cells wide along the map. At 31% water coverage, added lakes touched the reported Rivers network at 442 terrain cells. The border openings stayed in place. |
| Preview, sharing, and compatibility | Pass in local checks | Preview and sharing checks passed. Terrain checksums matched the previous source across 1,332 layouts for generator versions 1 to 14. |
| In-game checks | Pending | Repeat the five screenshot setups with the current generator. |

### Water coverage limits in 0.18.2

Generator 16 sets a water coverage range for each landscape. The Rivers range applies to lakes. Older setup codes retain their saved generator version and values. Selecting **Use current generator** adjusts water coverage to the nearest allowed value. Fjord now starts at 42% and Isthmus starts at 55%.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | Built from an isolated source copy. SHA-256 `c3b7f468dc0cb38f4c8bf57c8e18550fa6d16fab215449fc468b9979e01afd93` matches the DLL in `build/tesmio-water-ranges/plugins`. |
| Landscape limits | Pass in local checks | Reviewed terrain previews from the range sweep. For each preset, tested the minimum, default, and maximum with 32 seeds. All 960 layouts met their water or lake targets and matched generator 15 at the same settings. Checks also verified the protected forms of the two mainlands, Archipelago, Atoll, Peninsula, and Isthmus. |
| Preview and setup sharing | Pass in local checks | Both checks passed. Generator 16 rejected out-of-range values, and a generator 15 code kept its saved 90% Classic water value. |
| In-game slider limits | Pending | Select Archipelago, Fjord, Isthmus, and Rivers. Check the limits with the water slider and its tooltip. |

### Lake name and new setup defaults in 0.18.3

The landscape list shows **Lake** for the former Classic preset. New sessions start with **Rivers** and a fixed beach angle of 13 degrees. Setup codes keep the original Lake identifier and the saved beach angles.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | Built from staged source. SHA-256 `9ab8a1da8c1f624eebb2a8f867efe3ba73f8cdc9c9f4277b1e3c002ea2420b0f` matches the DLL in `build/tesmio-lake-rivers-defaults/plugins`. |
| First open and setup sharing | Pass in local checks | The preview check verified Rivers and 13 degrees on first open and verified the Lake name. The sharing check verified existing codes and retained the 5 degree fallback for codes from before beach settings were stored. |
| In-game defaults | Pending | Start a fresh game session. Open the panel and check Rivers, the fixed beach angle, and the Lake name in the landscape list. |

### Landscape list order in 0.18.4

The landscape list shows **Rivers** first and **Lake** second.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | Built from staged source. SHA-256 `5ddd5abb0b7270a0fdec7e494afb913ee9db7fa260bd576bd11d9973edae880a` matches the DLL in `build/tesmio-rivers-first/plugins`. |
| Dropdown order | Pass in local check | The preview check opened the dropdown with Lake selected and verified the order Rivers, Lake, Mainland. |
| In-game dropdown | Pending | Open the **Landscape** dropdown and check that **Rivers** is the first item. |

### Fjord side shores in 0.18.5

Fjord side shores grow with the interior landmass. The coast continues into the map margin at the angle measured near the playable border. Earlier generator versions retain their saved layouts.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | Built from staged source. SHA-256 `6b3ab7a22a27e2679a1c1a9d3b993c762d159f75f0fd9818184afd540ab0a2b6` matches the DLL in `build/tesmio-fjord-flanks/plugins`. |
| Fjord side shores and coverage | Pass in local checks | At 48% water on seed `5066777181439732252`, the shore offsets from the interior decreased from 52 and 48 terrain cells to 1 and 7. The rendered comparison showed both fixed strips removed. All 96 test layouts met their water targets at 40%, 48%, and 52%. The preview check passed. |
| In-game Fjord | Pending | Use the reported seed at 48% water and check both side shores. |

### Fjord water limit in 0.18.6

The Fjord water coverage control accepts 20% to 52%. The preview reports a difference when the sea and inlets require more water than the selected value.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `f8273f2c1d3deb8fb6bda74170c9374f49b89d4c55c883a385d4ccc63229d5e3` matches the build in `build/tesmio-fjord-water-min/plugins`. |
| Fjord limits and preview | Pass in local checks | Validation accepted 20% and 52% and rejected 19% and 53%. Seed `5066777181439732252` generated 33.61% water at the 20% target. All 96 Fjord shoreline cases and the preview check passed. |
| In-game slider | Pending | Select **Fjord** and drag the water coverage slider to its lower limit. |

### Isthmus coastline in 0.18.7

Generator 18 adds coves and headlands to both shores. The seed controls the size and position of these features on each shore.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | Built from staged source. SHA-256 `c914b0f667f215446795b398e8b16ac265245355223ee2c892c0196b2c786e95` matches the DLL in `build/tesmio-isthmus-coast/plugins`. |
| Shore shape and water coverage | Pass in local checks | All 132 layouts had one continuous landmass between opposite borders. At 45%, 55%, 62%, and 88% water, coverage was within 0.02 percentage points of the target. The cross sections were 76% to 123% of the mean width. The sample included seed `18303177144670168010`. |
| Preview checks | Pass in local checks | Preview projection, deposit richness, queue, and panel close checks passed. |
| In-game Isthmus | Pending | Select **Isthmus** and compare both shores at 62% water on seed `18303177144670168010`. |

### Elevation landforms in 0.19.0

Generator 19 adds **Mountain spine**, **High basin**, **Mesa country**, **Volcanic caldera**, and **Rift valley**. Setup format 12 stores the **River on valley floor** setting. It is off by default.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | Built from staged source. SHA-256 `d3f59644d41dbe639f3b13fa4885facdff5d1672f8ee5d7d8c44bbd511ab1353` matches the DLL in `build/tesmio-relief-landforms/plugins`. |
| Height patterns and river | Pass in local checks | Checked 240 layouts across 40 seeds. The spine crossed the playable area. Both ring profiles enclosed low ground. Mesa country had at least five separate raised areas per layout. Rift valley had two raised blocks. All 40 enabled rivers formed one channel between opposite map edges along the low floor. |
| Setup sharing | Pass in local checks | Format 12 restored the landforms and both river states. The same setup gave the same elevation grid. A format 11 setup decoded with the river off. Generator 18 rejected the new presets. |
| Preview and game data preparation | Pass in local checks | Checked visible controls, automatic preview refresh, and full map data preparation through a test handoff for all five presets and both Rift valley states. |
| In-game generation | Pending | Preview all five presets. Toggle the Rift valley river at the same seed. Generate one Rift valley with the river on and compare it with the preview. |

### Fjord water minimum in 0.19.1

Generator 20 sets the Fjord water range to 35% to 52%. Earlier shared setups keep their generator limits. **Use current generator** raises a lower value to 35%.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `4ca0814b301eb82d080ce99eacf71184f87b900af96d90bb1df3e4df55d8d078` matches the DLL in `build/tesmio-fjord-35/plugins`. |
| Limits, terrain, and sharing | Pass in local checks | Accepted 35% and 52% and rejected 34% and 53%. All 96 layouts at 35%, 42%, and 52% met the coverage tolerance and matched generator 19 elevations. A shared generator 19 setup at 20% still decoded and generated. |
| In-game slider | Pending | Select **Fjord** and drag **Water coverage (%)** to its lower limit. |

### Riverbank and beach edges in 0.19.2

Generator 21 smooths the distance to the shoreline before it applies the beach slope. The heightmap uses bounded cubic interpolation for layouts with water and land. Earlier generator versions use the original method.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `fc0d56d16890fe70861f7755e8d5021e716b765051bca05ca402775785372107` matches the DLL in `build/tesmio-smooth-shores/plugins`. |
| Diagonal riverbank | Pass in local checks | In the full-resolution heightmap, RMS distance from a straight contour fell from 17.19 m to 5.57 m at the waterline and from 12.17 m to 5.62 m at 16 m elevation. |
| Layout and preview | Pass in local checks | All 44 wet layouts kept the same planned land and water cells. Full-resolution water coverage changed by at most 0.233 percentage points. Fixed and varied beach slopes were included. The preview checks passed. |
| In-game topography | Pending | Generate **River delta** with seed `59`, enable **Topography**, and inspect a diagonal bank and the beach near the river mouth. |

### Landform controls in 0.20.0

Generator 22 adds height, width, and direction controls for the spine and basin rim. The deposit checkboxes keep the full patch on raised ground. Mesa country has one to three rivers and one to twelve plateaus with seed-based heights. Rift valley has a slope control and a maximum wall height. Setup format 13 stores these settings.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `ad445ca67875bb157f8ea318967d4789a3f61f173ee369ab65c69dabdcbb4058` matches the DLL in `build/tesmio-relief-controls/plugins`. |
| Spine, rim, and deposits | Pass in local checks | The height, width, and direction controls changed the terrain. All 150 checked patches stayed inside the raised area when the restriction was on. |
| Mesa layouts | Pass in local checks | 432 layouts across 48 seeds had the requested plateau count and two mouths per river. There were different plateau heights when two or more plateaus were present. The highest plateau met the selected height. |
| Rift valley and setup sharing | Pass in local checks | The wall profile responded to slope and height. The river kept its route. Format 13 restored the settings. All 18 tested generator 21 elevation grids matched the previous build. |
| Preview controls | Pass in local checks | The new controls appeared for their landscapes. Changes to the deposit checkbox, plateau count, and river count refreshed the preview. |
| In-game generation | Pending | Use seed `59` for all four presets. Check the long-axis direction and deposit overlays, then generate Mesa country with three rivers and six plateaus. Check the river and wall slope in Rift valley. |

### Mountain ranges in 0.21.0

Generator 23 adds **Mountain ranges**. The range count accepts 2 to 8 and starts at 4. The maximum height accepts 40 to 440 m above the plain and starts at 350 m. Setup format 14 stores both controls.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `36d8e08101be5f1fb2cd2a486b19248c8c8b8ae92b8928072ab06964a42fbbc3` matches the DLL in `build/tesmio-mountain-ranges/plugins`. |
| Range count, borders, and height | Pass in local checks | All 700 layouts across 100 seeds and all supported counts had separate raised regions at the test contour. The border and its inner margin stayed flat. The highest point met the selected height at both limits. |
| Preview, sharing, and handoff | Pass in local checks | Both controls appeared in the Terrain tab. Changing the values refreshed the preview and the full map data passed the test handoff. Format 14 restored both settings and the same terrain. A format 13 setup still decoded. |
| In-game terrain | Pending | Select **Mountain ranges** with seed `59`. Compare 2 and 8 ranges, then generate a map with 8 ranges at 350 m and check the ridges and borders. |

### Mesa country with zero rivers in 0.21.1

**River count** accepts 0 to 3 in Mesa country. At zero, the preview hides the beach controls and the generator places plateaus on a dry plain.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `614f5192d797bb17fb382dc75188a39a56725271e840d4cacaf7c5d23ea5cfdd` matches the DLL in `build/tesmio-mesa-zero-rivers/plugins`. |
| Terrain and setup sharing | Pass in local checks | 576 layouts passed across 48 seeds, river counts 0 to 3, and plateau counts 1, 6, and 12. All 144 dry layouts had zero water and kept the selected plateau count. A shared setup kept its river count of zero. |
| Preview and map preparation | Pass in local checks | Changing the river count to zero refreshed the preview, hid the beach controls, and produced full map data through the test handoff. |
| In-game generation | Pending | Select **Mesa country**, set **River count** to 0, and generate the map. |

### Mountain range dimensions in 0.22.0

Generator 24 adds **Range width (km)** and **Range length (km)**. The defaults are 1.3 km and 5 km. The generator can reduce either dimension to keep ranges separate and inside the playable border. Setup format 15 stores both targets.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `60ed280262e743d86bbd9482ea6d7b5d736126d66c42c781be4326a4b9d832ca` matches the DLL in `build/tesmio-range-size/plugins`. |
| Range dimensions | Pass in local checks | All 2,800 layouts passed the count, separation, border, and height checks across 100 seeds, all supported counts, and both limits of each dimension. A fixed-seed test confirmed that changes to either dimension change the raised area. |
| Preview and sharing | Pass in local checks | Both controls refreshed the preview. Full map data passed the test handoff. Format 15 restored the selected dimensions and the same terrain. |
| In-game generation | Pending | Select **Mountain ranges**, use seed `59` and four ranges, and change each dimension separately. Generate the preferred layout and check the ridges. |

### Winding mountain ranges in 0.23.0

Generator 25 varies the direction, width, and height along each ridge. It permits crossings. The range length target is 2 to 25 km along the ridge. The length tooltip shows the longest range in the preview.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `3c032cb8d2dd886290b6465af1effb0901f26bd79946e4228890d1faea137b09` matches the DLL in `build/tesmio-winding-ranges/plugins`. |
| Range count, length, and crossings | Pass in local checks | All 2,800 layouts met the count, height, and border checks. Of 1,400 layouts with a 25 km target, 1,316 had a range at 25 km. The low contour joined ranges in 1,376 long layouts. The rendered seed `1` layout showed a crossing with 2 ranges and a 2.5 km width target. |
| Preview and setup sharing | Pass in local checks | A 25 km setting refreshed the preview and produced a route longer than 8 km. Copy and paste preserved the terrain. All 24 test layouts with generator versions 23 or 24 matched the previous build. |
| In-game generation | Pending | Select **Mountain ranges** with seed `1`, 2 ranges, 2.5 km width, and 25 km length. Check the crossing and hover over the length control. |

### Ground height variation in 0.24.0

Generator 26 adds **Ground height variation (m)** to the Terrain tab for every landscape. The control accepts 0 to 30 m and starts at 0. Variation affects the plains and fades near shores, landforms, and customs approaches. Setup format 16 stores the setting.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `3d2ccd805b9f3dfbec7db081f2ee3b5af5c0cd50bb79d120bd74a7d1325169a2` matches the DLL in `build/tesmio-ground-variation/plugins`. |
| Terrain and placement | Pass in local checks | Tested 128 layouts across all 16 landscapes. Variation changed only baseline plain cells. Water coverage, coast coverage, and the border approaches stayed the same. The two raised-only deposit plans matched before and after adding variation. |
| Flat ground, preview, and sharing | Pass in local checks | Zero matched generator 25. A dry test map with zero hills was flat. The 15 m setting gave half the change of 30 m for the same seed. Changes refreshed the preview. Setup sharing restored the value and the same terrain. A format 15 setup decoded with zero variation. |
| In-game generation | Pending | Use **Lake** with seed `59`, set **Hill regions** to 0, and compare **Ground height variation** at 0 and 30 m. Generate the 30 m map and inspect the plains and banks. |

### Rift valley floor width in 0.24.1

Generator 27 adds **Valley floor width (km)**. The target accepts 1 to 8 km and starts at 2.87 km. It sets the distance between the bases of the valley walls. Setup format 17 stores the target.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `a05c89b8d38c67d844fea8274f4e1860f86df464d96e0c452a6e43c7fafcce55` matches the DLL in `build/tesmio-valley-width/plugins`. |
| Floor width and river | Pass in local checks | Tested 1,536 layouts across 64 seeds, both width limits, three slopes, two wall heights, and both river states. The floor widened as requested. The river route and bed elevations matched at both width limits. |
| Preview and sharing | Pass in local checks | The width control refreshed the preview and full map data passed the test handoff. Format 17 restored the selected width. Format 16 decoded with the default width. |
| In-game generation | Pending | Select **Rift valley**, keep the seed fixed, and compare widths of 1 and 8 km with the river on. |

### Mountain range rivers in 0.25.0

Generator 28 adds a river count of 0 to 3 to **Mountain ranges**. The preset uses the **Rivers** channel and lake rules. The default river count and lake coverage are zero. Setup format 18 stores the river count.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | Built version 0.25.0. SHA-256 `1e068de6570e0a8af77e50de30b88404b74446a97ceb35bd8e70a74a8888f684`. |
| Rivers, lakes, and sharing | Pass in local checks | Tested 96 layouts across eight seeds, zero to three rivers, and lake targets of 0%, 18%, and 38%. The water layout and bed elevations matched **Rivers** for the same river and lake settings. The dry layout matched generator 27. Setup sharing preserved the settings. |
| In-game generation | Pending | Select **Mountain ranges**, set three rivers and 10% lake coverage, and inspect the river crossings, banks, and ridge valleys. |

### Mesa plateau shapes in 0.25.1

Generator 29 varies plateau size, height, direction, outline, and wall slope. Some plateaus have a shelf below the flat top. Earlier generator versions use their original plateau shapes.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `7a0b53e5b44bc763bf755ebddac4a765dfe278c3122cfbcfffe31bed47bb9756` matches the DLL in `build/tesmio-mesa-profiles/plugins`. |
| Mesa terrain | Pass in local checks | All 576 Mesa layouts met their plateau count, peak height, and river mouth checks. The flat tops varied in height. The new shapes changed the terrain at fixed seeds and settings. |
| Combined preview and terrain | Pass in local checks | All 96 Mountain ranges river cases passed again. The terrain panel refreshed the preview when river and lake settings changed. Full map data passed the test handoff. |
| In-game generation | Pending | Preview **Mesa country** at seed `59` with six plateaus. Check their outlines and side profiles. Use **Mountain ranges** with three rivers and 10% lake coverage for the waterways check. |

### Mountain spine gravel in 0.25.2

Generator 30 lets gravel use ordinary dry ground in **Mountain spine** when **Deposits on the spine only** is on.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `47c307ecc3d34a33a791b648b20dddf21588580626ca92b2d10f8debaafd35b6` matches the DLL in `build/tesmio-spine-gravel/plugins`. |
| Deposit plans | Pass in local checks | Tested 128 restricted plans across 32 seeds, Mountain spine and High basin, and ground variation at 0 and 30 m. The spine gravel matched the unrestricted gravel plan. 238 patch centres were below the spine elevation limit. The other resource plans and the High basin plans matched generator 29. |
| In-game generation | Pending | Select **Mountain spine** at seed `1`. Turn on **Deposits on the spine only** and check the gravel overlay on the plains. |

### Irregular hill formations in 0.26.0

Generator 31 adds hills to ordinary land on every landscape. Hill coverage targets the approximate percentage of ordinary dry land with hill formations. The seed creates irregular clusters with branching ridges, separate broad and sharp peaks, carved ravines, and uneven slopes. The formations leave water, shore margins, map edges, and the main feature areas of special landforms clear. Set coverage to 0 for no added hills. The Terrain tab uses one **Hill coverage (%)** control. Setup format 19 stores the setting. The handcrafted examples supplied for this change show branching ridge groups, broad slopes, and mixed peak shapes. The [official map reference](https://wiki.hoodedhorse.com/Workers_Resources_Soviet_Republic/Maps) also shows the game’s flatland-with-hills terrain style.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | Built version 0.26.0. The packaged plugin SHA-256 is `deb2175dcf435988bd0f17a67a97ae952f942b3be45f33f34e6c6a37d4a83e59`. |
| Landscape coverage and repeatability | Pass in local checks | Checked 0%, 30%, and 70% coverage on all 16 landscape presets with seed 59. The same seed and settings gave identical terrain. Water and coast measurements did not change. At 30%, measured coverage ranged from 30.1% to 36.8%. At 70%, it ranged from 70.0% to 75.1%. |
| Setup sharing | Pass in local checks | Format 19 round-tripped a Mountain spine setup with hill coverage set to 47%. |
| Preview and in-game UI | Pending | Check the control and preview. Generate maps to inspect the hills. |
| In-game terrain | Pending | Load **Lake** and **Mountain spine** with hill coverage at 30%. Compare each with coverage 0. Check ridges, peak shapes, ravines, the main spine, and placement on ordinary land. Also inspect one water-heavy preset such as **Archipelago**. |

### Gravel texture on rocky slopes in 0.27.0

Generator 32 applies the gravel terrain texture to dry slopes of 32 degrees or more on every landscape. The map seed selects a coverage target from 80% to 95% and creates broad, lightly varied gaps across the steep ground. Existing gravel deposits stay in the mask. Earlier generator versions keep the deposit-only gravel texture.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | Built version 0.27.0. Plugin SHA-256: `c618e92b7cbdcfba8c46ece44935cf265d841576ec0cf086265c506dd43c8d43`. |
| Gravel coverage and repeatability | Pass in local checks | Checked all 16 landscapes at seed 59. Gravel covered about 89.3% of dry ground at or above 32 degrees. Repeated seeds matched; a changed seed changed the mask. Flat ground received no rocky texture. |
| In-game terrain | Pending | Check **Lake**, **Mountain spine**, and **Mountain ranges**. Confirm steep sides use gravel texture, small gaps remain, and flat ground stays unchanged. |

### Varied relief landforms in 0.28.0

Generator 33 adds hill-like surface relief to four special landscapes. **Mountain spine** keeps one main ridge and adds irregular branches, peaks, and lower saddles. **Mountain ranges** varies ridge width and height along each route. **Mesa country** keeps flat tops and gives the outer slopes uneven profiles. **Rift valley** keeps its valley floor and adds more height changes to its raised walls. The map seed controls the detail. Generator 32 and earlier keep their original landforms.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | Built version 0.28.0. Plugin SHA-256: `e84649851adb65e636e40298087530327e7f077d7c32160a71ebcef6894a45ef`. |
| Terrain shape and repeatability | Pass in local checks | Seed 59 changed 33,857 cells on **Mountain spine**, 22,369 on **Mountain ranges**, 18,166 on **Mesa country**, and 56,874 on **Rift valley** compared with generator 32. Generator 33 repeated exactly for all four. Observed peaks were at the configured height limits. |
| In-game terrain | Pending | Check **Mountain spine**, **Mountain ranges**, **Mesa country**, and **Rift valley**. Confirm each main shape remains clear while peaks, slopes, and ravines show more variation. |

### More gravel on steep faces in 0.28.1

Generator 34 measures slopes on the exported game heightmap. It uses adjacent height differences to detect steep faces near crests, starts at 24 degrees, and targets 92% to 95% coverage with smaller gaps. Earlier generator versions use their original gravel rules.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `ba8aa17b1e23e6a3f76da499df00979c4616345f6f5ad385e702b5610ead6091` in `build/tesmio-rugged-landforms/plugins`. |
| Local gravel mask | Pass | Seed 59 on **Mountain spine** increased from 25,219 to 102,469 fully painted texture samples. A synthetic 26 degree face had 93.23% coverage. A flat surface received no automatic gravel. Reusing the game heightmap and generating it on demand gave identical masks. |
| In-game terrain | Pending | Generate a new map in 0.28.1. Check that steep slopes and crests show more gravel with small grass gaps. |

### PowerShell launch script

Run `Launch-Game.ps1` from PowerShell. The script uses the project test runtime and the installed game by default. Set `-GameDirectory` or `-RuntimeDirectory` to use a different folder.

| Check | Result | Evidence |
| --- | --- | --- |
| Script and paths | Pass | PowerShell parsed the script. All default launch files exist. The script reported a missing executable before starting the launcher. |
| Game launch with the original script | Pass with a shell error | The loader log shows COMRADE 0.28.1 initialized and received a DirectX 11 frame. PowerShell reported an empty exit code while the launcher was still running. |
| Launcher exit handling | Pass in local checks | The script waits for the launcher process and reads its exit code. Simulated exit codes 0 and 42 passed. A game launch with the corrected script is pending. |

### Varied peninsula in 0.28.2

Generator 35 varies the bend, width, and reach of the peninsula. The seed sets the position and width of the land connection. Land grows from this connection, and the coast continues beyond the playable border. Generator 34 and earlier keep their original peninsula shapes.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `face4b1812d65bb14d052b602ae082fd2b44d22c67f98753c9aaafc221d7aa4a` matches the DLL in `build/tesmio-varied-peninsula/plugins`. |
| Terrain and border | Pass in local checks | Checked 516 layouts at 30%, 38%, 55%, and 72% water, including seed `15526984166873197850`. Each layout had one connected landmass and touched one playable edge. The main body stayed connected after a three-cell shoreline inset. The maximum water error was 0.0012 percentage points. At 38% water, border spans ranged from 89 to 192 terrain cells. |
| Repeatability and other presets | Pass in local checks | A repeated generator 35 seed gave the same elevation. At seed 128, all 15 other presets matched generator 34 at their default water settings. |
| In-game terrain | Pending | Select **Peninsula**, set water coverage to 38%, and paste seed `15526984166873197850`. Select **New seed** several times. Check the outline and border connection, then select **Generate** and inspect the coast. |

### Fjord shore hills in 0.28.3

Generator 36 adds steep faces and low hills along fjord shores. They taper inland. The map seed sets the height, the inland reach, and the location of open banks. The hills are part of the Fjord preset. Hill coverage controls the hills on ordinary land. Generator 35 keeps its original terrain.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `06713c9fe33c8d3df6b17a7a4174664c96d2849cede815dc87d64bb8ea7bb041` in `build/tesmio-fjord-shore/plugins`. |
| Fjord terrain | Pass in local checks | Checked seeds 1 to 32 at 35%, 42%, and 52% water, with hill coverage at 0%. All 96 layouts had open banks, low hills, and shore slopes steeper than 45 degrees. Peak added height ranged from 179 to 302 m. Water and coast measurements and underwater elevations matched generator 35. Seed 1 repeated exactly. |
| Other presets | Pass in local checks | At seed 32, the other 15 presets matched generator 35 at their default water settings. |
| In-game terrain | Pending | Select **Fjord** with seed 1, 42% water, and 0% hill coverage. Generate the map and inspect the steep faces, lower hills, and open banks along the inlets. |

### Broader fjord hills in 0.28.4

Generator 37 extends the hills inland with broader slopes and a longer taper. The taper limit varies from about 3.1 to 5.6 km from the first bank sample. Generator 36 keeps the shorter slopes.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `c68aab672c943347e5c3ce536ff940d4cb488945627edd71b3429d78470030bb` in `build/tesmio-broad-fjord/plugins`. |
| Inland reach and shoreline | Pass in local checks | All 96 layouts at seeds 1 to 32 and water targets of 35%, 42%, and 52% gained more land with at least 30 m of added height at least 2 km from water. Total grid samples that met both limits increased from 13 to 221,350. All layouts kept open banks, low hills, and shore slopes steeper than 45 degrees. Water and coast measurements and underwater elevations matched generator 35. Seed 1 repeated exactly. |
| Other presets | Pass in local checks | At seed 32, the other 15 presets matched generator 35 at their default water settings. |
| In-game terrain | Pending | Select **Fjord** with seed 1, 42% water, and 0% hill coverage. Generate the map and follow the high slopes from the shore into the interior. |

### Isthmus islands in 0.28.5

Generator 38 places one to three islands along each shore of **Isthmus**. The seed sets their count, size, and position. The islands follow the curve of the main strip. Their area counts toward the water coverage target. Generator 37 and earlier keep their original terrain.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `f75c65369650920643cb856186df98fb41ae5c33b4d2f90f8de4c845074366c7` in `build/tesmio-isthmus-islands/plugins`. |
| Island and strip shape | Pass in local checks | Checked seeds 1 to 512 and seed `18303177144670168010` at 45%, 55%, 62%, and 88% water. All 2,052 layouts had one to three detached islands per shore and one connected main strip. Island areas ranged from 1.20 to 3.50 km². The minimum ratio of length along the strip to maximum width was 1.76. The maximum water error was 0.00119 percentage points. |
| Repeatability and other presets | Pass in local checks | At seed 59, repeated generation gave the same terrain for all 16 presets. The 15 other presets matched generator 37. Generator 37 still made a single strip for Isthmus. |
| In-game terrain | Pending | Select **Isthmus** at 62% water and paste seed `18303177144670168010`. Check both shores in the preview. Select **Generate** and check that water separates the islands from the main strip. |

### Winding mainland shores in 0.28.6

Generator 39 varies the shoreline setback along the three sea-facing edges of **Mainland**. The map seed controls the bends. The same profile sets the minimum width of the water and guides land growth.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `18410248b42bd75afdcb8958574f518ca7cf5674faba1946746ae45b3aa73fcd` in `build/tesmio-winding-mainland/plugins`. The DLL also includes the local deposit randomize change. |
| Mainland coast and water coverage | Pass in local checks | Compared 640 layouts from seeds 1 to 128 at 20%, 25%, 35%, 55%, and 88% water. At 20% and 25%, the longest straight horizontal or vertical coast decreased from 111 to 26 cells (8.67 to 2.03 km). Across all tested coverage values, the longest run was 29 cells. The maximum water error was 0.00060 percentage points. Land touched one playable edge in every test. |
| Repeatability and other presets | Pass in local checks | Seed 59 repeated exactly at all five water settings. The other 15 presets matched generator 38 at seed 128 and default water settings. |
| In-game terrain | Pending | Select **Mainland** at 25% water with seed 25. Check the preview, then select **Generate** and follow the coast near each sea-facing map edge. Repeat at 20% water with seed 11. |

### Mainland selector removal in 0.28.7

The landscape selector omits **Mainland**. Existing Mainland setup codes can still load and generate their original terrain. **Split mainland** and **Peninsula** remain in the selector.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build and test DLL | Pass | SHA-256 `15770bd6eeadab4b3e8c68198e3c2c1effa98c9bf44bb48eb21229da40b57c2f` in `build/tesmio-mainland-removed/plugins`. This DLL also includes the local deposit spacing edit. |
| Setup compatibility | Pass in local checks | Shared setup codes for Mainland, Split mainland, and Peninsula preserved the settings and terrain for generator versions 35, 38, and 39. |
| In-game selector | Pending | Open the landscape selector. Confirm **Mainland** is absent. Select **Split mainland** and **Peninsula** and check their previews. |

### Peninsula offshore islands in 0.28.8

Generator 40 adds the **Offshore islands** control for Peninsula. Select 0 to 4 islands. The seed varies their size, shape, and position. The generator reduces the area of the main peninsula by the area of the new islands to keep the water coverage target. Setup format 20 stores the count.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The local test DLL has SHA-256 `0f1ec4c5db43f104dd7c2c4458e2bbdac233226b31b301ca6b7fdf319f8e7587` in `build/tesmio-peninsula-islands/plugins`. The DLL also includes the local deposit spacing edit. |
| Terrain | Pass in local checks | Tested 2,064 layouts with seeds 1 to 128 and 15526984166873197850 at 30%, 38%, 55%, and 72% water. Each layout had the requested number of detached islands and one landmass that touched one playable edge. The maximum water error was 0.00119 percentage points. |
| Setup sharing | Pass in local checks | A setup with four islands preserved its settings and terrain after encoding and decoding. The decoder accepted a format 19 setup with generator 39 and a count of zero. Its terrain matched generator 40 with zero islands. Validation rejected a count of five. |
| In-game terrain | Pending | Select **Peninsula**, set water coverage to 38%, and compare **Offshore islands** at 0 and 4. Change the seed to check the variation. Select **Generate** and check the islands and the land connection. |

### High basin selector removal in 0.28.9

The landscape selector omits **High basin**. Players can still paste and generate existing High basin setup codes.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The test DLL in `build/tesmio-high-basin-removed/plugins` has SHA-256 `58909ac31e63822ed201018ca47ccf301c4d4e0d99b0683258c5955f42ad6bc1`. It includes the local deposit spacing edit. |
| Setup sharing | Pass | High basin, Mesa country, and Volcanic caldera kept their settings and terrain after setup encoding and decoding with generator versions 19, 39, and 40. |
| In-game selector | Pending | Open the landscape selector and check that High basin is absent. Select Mesa country and check its preview. |

### Mountain range deposit restriction in 0.28.10

Generator 41 adds **Deposits on the ranges only**. Setup format 21 stores this setting. The checkbox starts off. When it is on, deposit patches, including gravel patches, must fit on raised range terrain. The rocky slope texture can still add gravel to steep slopes.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The test DLL in `build/tesmio-range-deposits/plugins` has SHA-256 `0d9a331ae7b38637fc3d4e45ed555098790a608b6e6a84c5416d509ce650d701`. The build includes the local deposit spacing edit. |
| Placement and terrain | Pass in local checks | Compared the checkbox on and off at 0% and 18% water and with ground height variation of 0 and 30 m. In all four cases, terrain elevations matched and deposit placement changed. All 42 restricted patch centers were on raised range terrain. With the checkbox off, terrain and deposits matched generator 40. |
| Setup sharing | Pass in local checks | Format 21 preserved the enabled option. Format 20 loaded with the checkbox off. |
| In-game control | Pending | Select **Mountain ranges** with seed 1. Open the deposit preview and compare placement with the checkbox off and on. Generate a disposable map with the checkbox on and inspect the deposits. |

### Base ground height in 0.28.11

**Base ground height (m)** accepts whole metres from 0 to 100. The default selection is 32 m. The generator adds 0.25 m and uses the result for flat ground. Setup format 22 stores the whole-metre value. Older setup codes use 32 m.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The test DLL in `build/tesmio-ground-base-height/plugins` has SHA-256 `3ff83fdacf58505eef6b6981744373988d1ff9ada5ee878ab2e58eab22397285`. It also includes the local deposit spacing edit. |
| Terrain | Pass | Checked flat ground at 0.25, 32.25, 57.25, and 100.25 m. Also checked Mountain spine, water coverage and underwater heights, and ground variation at the minimum base height. |
| Setup sharing | Pass | The selected height survived a copy and paste. Format 20 kept the original 32.25 m terrain. The decoder rejected a fractional height and values outside the allowed range. |
| In-game terrain | Pending | Open the advanced Terrain panel. Set hills and ground variation to 0. Set **Base ground height (m)** to 57, then generate a map and check the elevation of flat ground. |

### Minimum base ground height in 0.28.12

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The test DLL in build/tesmio-min-base-height/plugins has SHA-256 be522f9753423c2793004a0a8966544e142b2513d1660b28981dc8745759e100. It includes the local deposit spacing edit. |
| Minimum height | Pass | A selection of 2 m produced flat ground at 2.25 m and survived setup sharing. Setup validation rejected 0 and 1 m. The default, upper limit, water, variation, and relief checks also passed. |
| Game control | Pending | Check that the Terrain slider stops at 2 m and the tooltip describes the base height. Generate a flat map at the minimum and check its elevation. |

### Setup files in 0.28.13

**Save setup** stores the current generator settings in a JSON file. **Load setup** uses the same validation as **Paste setup** and updates the preview after a successful load. The game settings from the previous menu are outside the setup file.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The DLL in build/tesmio-setup-files/plugins has SHA-256 ed5294ca5cbb5b940120db8066c524ff46e03e21cbfe9be933d4580452df3b82. The DLL includes the local deposit spacing edit. |
| Local file checks | Pass | build/setup-file-check/check.cmd checked a settings round trip with a Unicode filename. It also checked replacement, invalid content, missing paths, failed replacement, and the 8 KiB size limit. |
| In-game file dialogs and preview | Pending | Open the advanced panel from Random Map Settings. Set a seed, landscape, and deposit options. Save a setup, change the settings, and load the file. Check that the settings and preview return. Restart the game and load the same file. Cancel the file dialog and try an invalid JSON file. Check that both actions keep the current settings. |

### Grouped left control panel in 0.28.14

The Terrain tab shows Landscape and Biome before the settings groups. Seed and setup follows the active tab. The settings scroll above the footer. The preview and legend stay beside the controls when space permits.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The DLL in build/tesmio-grouped-panel/plugins has SHA-256 `d4d1b13940690a84544e2454ad2d900e5fc980e7f63da5756e5cf0eafcba631c`. The test DLL includes the local deposit spacing edit. |
| Local panel check | Pass | The ImGui check at 640 × 480 verified the default group states for Rivers, Mountain spine, Mountain ranges, Archipelago, and Lake. It verified the Rift valley shore controls with the river off and on, and checked both beach slope modes. It loaded a generator 40 High basin setup and checked the name, rim controls, and Use current generator action. Back and Generate appeared below Seed and setup. |
| Setup files and legacy terrain | Pass | The setup file checks passed. Nine legacy setup round trips for High basin, Mesa country, and Volcanic caldera kept their terrain. |
| In-game panel | Pending | Run the grouped-panel test runtime. Check the selector groups, group states, keyboard navigation at the smallest game window size, preview updates after seed edits and setup loads, and footer access while scrolling. Load build/grouped-panel-check/high-basin.json to check the High basin controls. |

### Named setups in 0.28.15

The installed Earthworks source in src/core/user_settings.cpp stores global settings in %LOCALAPPDATA%\EarthworksPlanning\settings.ini. COMRADE uses the same per-user location pattern and stores each named setup as JSON in %LOCALAPPDATA%\COMRADE\Setups. Load setup lists JSON files in that folder. Save setup requires a name and preserves files with the same name.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The DLL in build/tesmio-named-setups/plugins has SHA-256 085baf84c4fd52fc0356df75b4e33da181e14f15fd643e538d4f761c650326a8. It includes the local deposit spacing edit. |
| Local storage | Pass | build/named-setup-check/check.cmd used a workspace copy of Local AppData. It checked folder selection, invalid names, two setup round trips, and protection against an overwrite, including names that differ only in case. |
| In-game setup controls | Pending | Open Seed and setup. Save two different setups by name. Select Load setup and load each entry. Confirm the settings and preview return. Restart and check that both entries remain available. |

### Save and load panel in 0.28.16

The Save and load setups button opens a small panel with a list of saved setups, a name field, and Save setup, Load setup, and Close buttons. Load setup becomes available when the player selects a name. The panel stays open after a save or load.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The DLL in build/tesmio-setup-panel/plugins has SHA-256 e0f5f32fcae99564b5047f4375729f718b011e37e22de7caa7fcf910e6e87121. It includes the local deposit spacing edit. |
| Local panel | Pass | build/setup-panel-check/check.cmd opened the panel at 640 x 480, entered a name, saved a setup, selected it from the refreshed list, and loaded it. It confirmed that Escape closes the setup panel and that the setup panel can open again. |
| In-game panel | Pending | Open Seed and setup and select Save and load setups. Save two named setups. Select each entry and use Load setup. Confirm that the settings and preview return. Use Escape to close the small panel and confirm the generator stays open. |

### Setup button in the footer in 0.28.17

Save and load setups is in the generator footer, between Back and Generate. The button is visible when Seed and setup is closed.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The DLL in build/tesmio-setup-footer/plugins has SHA-256 a4d8f2e2af41a26be8fe3c0dd7d8e8487f7ec1e4e0475f50ca5668d9c7944eed. It includes the local deposit spacing edit. |
| Local panel | Pass | build/setup-footer-check/check.cmd clicked the footer button in the full generator at 640 x 480 with Seed and setup closed. Escape closed the setup panel and kept the generator open. The existing save and load panel test also passed. |
| In-game panel | Pending | Open the advanced generator and leave Seed and setup closed. Check the footer button on each tab and after scrolling. Select it and confirm that the setup panel opens. |

### Overwrite and delete setups in 0.28.18

Select a saved setup to put its name in the name field. Save setup asks for confirmation before it replaces an existing file. Delete asks for confirmation before it removes the selected file. Cancel or Escape closes the prompt and keeps the file.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The DLL in build/tesmio-setup-edit/plugins has SHA-256 dbda326f5f1fc086f8a979850e0a744e18c23b71d927a8a05f0ae926e6436418. It includes the local deposit spacing edit. |
| Local panel | Pass | build/setup-edit-check/check.cmd saved and loaded a setup at 640 x 480. It checked that the file kept its contents until overwrite confirmation and that Escape canceled the prompt. It canceled one deletion and confirmed another. The footer test also passed. |
| In-game controls | Pending | Save a disposable setup, change the landscape, and save with the same name. Cancel once, then confirm and load the updated setup. Select Delete, cancel once, then confirm. Check that the setup disappears from the list. |

### Generate button label

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The test DLL in build/tesmio-generate-label/plugins has SHA-256 66e3ae0ccafdc55c35fe33f0bd6d5e3a8e0223d7b2bbf7b0293cceb3e6dc20fc. It includes the local deposit spacing edit. |
| In-game control | Pending | Request more customs houses than the preview can place. Check that the warning appears and the button reads Generate. Select Generate and check that the map opens with the available sites. |

### Start the game from Generate in 0.28.19

When generation completes, the plugin activates the selected biome in the stock menu. The stock game starts the map with the selected gameplay settings.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | `build.cmd` built the test DLL in `build/tesmio-one-click/plugins`. SHA-256 `61904362eb5312e8656909bdc2dd00c9a2db8eb4fac9d941203516800f8b1976`. This test DLL also contains the local deposit spacing edit. |
| Stock menu paths | Pass by executable inspection | WRSR 1.1.1.13, Steam build 24922914. The loop checks Default, Desert, Jungle, and Siberia in that order. The plugin checks the icon hit test, click call, and start flag instruction before it installs the hooks. |
| Handoff checks | Pass | `build/check_launch_flow.cmd` checked the biome gate, terrain, stock path match, cancellation, and retry with test data. |
| In-game start | Pending | Select Generate once and wait for the Default map. Check the minimap and start year. Return to the menu and repeat with an available DLC biome. Check that Cancel generation keeps the game on the setup screen. |

### Launch controls in 0.28.20

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | `build.cmd` built the DLL in `build/tesmio-launch-controls/plugins`. SHA-256 `5c6fff5f6064486eabdbd3e6e00dbd397851f182179e4221952d5a3ff20d347e`. The DLL also contains the local deposit spacing edit. |
| Launch controls and handoff | Pass in local checks | The source has no Cancel launch button or Map ready prompt. Cancel generation remains available while the map is in progress. `build/check_launch_flow.cmd` passed. |
| In-game controls | Pending | Select Generate. Check that only the start message appears during the handoff. Repeat and select Cancel generation while the map is in progress. Check that the setup panel stays open. |

### Generate button position

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The DLL in build/tesmio-generate-position/plugins has SHA-256 69191bf10a4e903ebb4195d0654812c8204b85d0bc22c542e95dd0741e5c7784. It includes the local deposit spacing edit. |
| Local panel | Pass | The ImGui check at 640 x 480 and 1920 x 1080 confirmed that Generate and Cancel generation align with the right edge of the footer and clear the setup button. |
| In-game panel | Pending | Open the advanced generator. Check the bottom right of the panel on each tab and while the settings scroll. Select Generate and check the position of Cancel generation. |

### Customs links to the map edge

The plugin places the planned land customs houses and power connections after the stock border placement loops. The game then scans its building list and adds the border links.

| Check | Result | Evidence |
| --- | --- | --- |
| Stock link pass | Pass by executable inspection | WRSR 1.1.1.13, Steam build 24922914. The clock call at RVA `0x4E9036` follows the stock border placement loops. The scan at `0x4EC97E` includes all three stock land house types and `eletric_transformator_customin`. It selects road, rail, and power networks for the border connectors. |
| Windows x64 build | Pass | The test DLL in `build/tesmio-customs-border-links/plugins` has SHA-256 `c3d371e17793610195b11e620e07cc69c82b87b8a8de777facaa1460cd2a322d`. This DLL includes the local deposit spacing edit. |
| Local regression checks | Pass | `build/check_customs.cmd` checked customs planning, including the power offsets and all four sides. `build/check_launch_flow.cmd` checked the map handoff and retry. |
| In-game links and reload | Pending | Generate an empty map with one of each land house type per faction. Check the road, rail, and power links from the outward connectors to the map edge. Save to a new slot, reload, and check the links again. |

### Default base ground height in 0.28.21

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The test DLL in build/tesmio-default-base-height/plugins has SHA-256 7350616d6c7a615dbd3b9ec14d2aea708c9ac658776023c456f2274b7c6829a2. It includes other local changes. |
| Default and setup sharing | Pass | The default selection of 10 m produced flat ground at 10.25 m and survived setup sharing. A setup from before format 22 kept the original base height of 32 m. |
| In-game default | Pending | Open Ground on the Terrain tab in a fresh game session and check that Base ground height shows 10 m. |

### Biomes DLC access in 0.28.22

The Terrain tab shows only the biomes that the game can open. When Default is the only choice, the tab hides the Biome control. If access changes while a DLC biome is selected, Generate stays disabled for that biome and the player can select Default.

| Check | Result | Evidence |
| --- | --- | --- |
| Steam DLC detection | Pass by executable inspection | WRSR 1.1.1.13, Steam build 24922914. At RVA 0x25FE23, the game calls the Steam Apps function in slot 0x38 with app ID 2499360. The installed Steam DLL uses the same slot in its BIsDlcInstalled export. The game stores the result in its DLC availability flag and can clear the flag during its local content checks. The stock menu reads that flag at RVA 0x28127F. The plugin uses the same flag and checks each biome's terrain, script, and material files. [Steamworks API](https://partner.steamgames.com/doc/API/ISteamApps#BIsDlcInstalled), [Biomes DLC](https://store.steampowered.com/app/2499360/) |
| Windows x64 build | Pass | The DLL in `build/tesmio-biome-dlc/plugins` has SHA-256 `3d4bff24689db173182c76b88e327f816faa77d4717bec6f7eb9898fcca5f9fc`. It includes the local deposit spacing edit. |
| Biome controls and setup access | Pass in local checks | `build/check_biome_panel.cmd` checked the labels with DLC access off, with one biome missing, and with all biomes available. It also checked recovery to Default and setup loading with access off and on. `build/check_launch_flow.cmd` checked that terrain files alone do not enable DLC biomes. It also checked the Jungle launch path. |
| In-game DLC access and generation | Pending | With the DLC enabled in Steam, generate Desert, Jungle, and Siberia. Copy a DLC setup. Exit the game, disable the DLC in Steam, and start the test build again. Check that the Biome control is absent, the copied setup is refused, and Default generates. Repeat the hidden-control check on an account without the DLC, if available. |

### Generator entry button

| Check | Result | Evidence |
| --- | --- | --- |
| Entry button | Pass by source review | Random Map Settings shows only the Advanced Map Generator button when it is available. Launch errors appear in the generator panel. |
| Windows x64 build and launch checks | Pass | The test DLL in `build/tesmio-entry-button/plugins` has SHA-256 `79637d44f5d84ae168b3989047ece1cf02ce81651a98c47f7e579cf2e0c56d6a`. It includes the local deposit spacing edit. `build/check_launch_flow.cmd` passed. |
| In-game entry button | Pending | Open Random Map Settings. Check that the button has no text beside or below it. If a customs placement warning occurs, return to Random Map Settings and check the button again. |

### Load with Default in 0.28.23

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | The DLL in `build/tesmio-biome-fallback/plugins` has SHA-256 `f354230e4087be49b4c1e1054d2b211d61f5534f33ecd3f22efd5b8ed056eaae`. It includes the local deposit spacing edit. |
| Setup fallback | Pass in local checks | `build/check_biome_fallback.cmd` used a pasted Jungle setup and a saved Jungle setup with DLC access off. It checked **Cancel**, Escape, and **Load with Default**. The settings and preview request matched the setup after the biome change. The saved file kept its original contents. With DLC access on, the same code loaded Jungle. Invalid setup text still gave an error. |
| Saved setup controls | Pass in local checks | `build/setup-edit-check/check.cmd` checked save, load, overwrite, delete, and Escape. |
| In-game fallback | Pending | With the DLC enabled, save and copy a DLC setup with known settings. Restart with the DLC disabled. Paste the code and select **Cancel**. Paste it again and select **Load with Default**. Repeat from **Save and load setups**. Check the seed, settings, preview, and generated Default map. |

### Randomize customs house counts

On the **Customs houses** tab, select **Set customs house counts** to enable **Randomize**. Each roll changes the mix of house types for West and Soviet. The roll requests 0 to 2 houses per type and at least one house per faction. It keeps the map seed and minimum spacing.

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 build | Pass | `build.cmd` built the DLL in `build/tesmio-customs-randomize/plugins`. SHA-256 `98a60c6eb3813612440ee6fadc05c68b640e85dd291881688185a15420b799eb`. This DLL includes the local deposit spacing edit. |
| Customs planner | Pass | `build/check_customs.cmd` passed. |
| In-game controls | Pending | Set a minimum spacing and select **Randomize** several times. Check that the counts and preview update and that the spacing and map seed keep their values. Clear **Set customs house counts** and check that the button is disabled. |

### Workshop installer

The Workshop installer package contains both installer files, installation instructions, and plugins/AdvancedMapGenerator.dll. The CMD file starts the PowerShell script and shows its result. The script copies only the COMRADE DLL.

| Check | Result | Evidence |
| --- | --- | --- |
| Package | Pass | The Windows x64 Release build reported version 0.28.23 at configure time. CMake staged the four files in build/workshop-installer. DLL SHA-256 is 98a60c6eb3813612440ee6fadc05c68b640e85dd291881688185a15420b799eb. The build includes the local deposit spacing edit. |
| Install and update | Pass | A local Steam Workshop folder fixture used a copy of the TesmioLoader b0.3.7 DLL and INI. The CMD file found the game folder and created the plugins folder. The PowerShell script updated an existing DLL with an explicit loader path. The installed DLL matched the package hash. The INI and a second plugin kept their contents. |
| Failure handling | Pass | An invalid loader folder and a package with a missing DLL each returned exit code 1. The invalid loader folder received no files. |
| Workshop download and in-game load | Pending | Download the published item, run the CMD file, and start the game through TesmioLoader. Open Random Map Settings and select Advanced Map Generator. |

### COMRADE Workshop item 3843110144

| Check | Result | Evidence |
| --- | --- | --- |
| DLL name | Pass | CMake specifies AdvancedMapGenerator.dll as the Windows plugin output. The Windows x64 Release build, installer, and launch script use that name. |
| Local Workshop files | Pass | The CMD file, PowerShell script, and installation instructions match the staged package. The DLL in the item's plugins folder matches the latest build (0.28.23), SHA-256 98a60c6eb3813612440ee6fadc05c68b640e85dd291881688185a15420b799eb. The configuration and preview hashes did not change. |
| Workshop upload and in-game load | Pending | Upload the item, then check the download and in-game load. |

### License and AI disclosure

| Check | Result | Evidence |
| --- | --- | --- |
| Project license and third-party notices | Pass | CMake staged the GPL version 3 text, project license statement, and both third-party licenses. All four files matched their source hashes. The Windows x64 Release DLL is 0.28.23 with SHA-256 98a60c6eb3813612440ee6fadc05c68b640e85dd291881688185a15420b799eb. |
| Workshop release | Pending | Include the license files with the DLL and provide the source for the exact build. The AI disclosure is in description.txt. |
| Workshop work-in-progress license files | Pass | All four license files in `media_soviet/workshop_wip/3843110144` matched the SHA-256 hashes of their repository copies. The DLL in that folder had SHA-256 `1a53c1d44a0b7e1a69c1e4ba39f74e1b14bbebe6cd1941ec2885f05b6237f50c`. |

### Stock menu launch with Earthworks in 0.28.24

| Check | Result | Evidence |
| --- | --- | --- |
| Installed 0.28.23 | Fail | WRSR 1.1.1.13 and TesmioLoader b0.3.7 loaded COMRADE and Earthworks Planning. The loader log records two Default attempts and three Desert attempts. COMRADE prepared each map. The stock menu failed to queue each map. |
| Cause by source review | Pass | Earthworks wraps the shared mouse press import. Its wrapper calls the previous hook and changes the return address that COMRADE used to identify the stock icon call. COMRADE now uses a separate slot for that stock call. Normal input still goes through the current shared import. |
| Windows x64 Release build | Pass | Version 0.28.24 in `build/tesmio-menu-compat/plugins`, SHA-256 `b8b7d1c7ed0e66277c50d010effec3992c2918873096df948dddc18e6d0cda3d`. The runtime uses copies of the user's loader, configuration, and other plugins. The DLL includes the local deposit spacing edit. |
| Local handoff checks | Pass | `build/check_launch_flow.cmd` passed for biome access, terrain, stock path selection, cancellation, and retry. |
| In-game launch | Pending | Use the project test runtime with Earthworks enabled. Select **Don't build anything** and generate Default, then Desert. Check that each map opens. Check the test loader log for the queue and terrain handoff. |

### Launch failure message

| Check | Result | Evidence |
| --- | --- | --- |
| Windows x64 Release build and message | Pass | Version 0.28.24 in build/tesmio-launch-message/plugins, SHA-256 1a53c1d44a0b7e1a69c1e4ba39f74e1b14bbebe6cd1941ec2885f05b6237f50c. The DLL contains the new launch failure message. |
| In-game message | Pending | If the stock menu cannot start the map, reopen the generator and check that the error tells the player to disable the other installed DLL mods and try again. |

### Deposit writes with the TesmioLoader texel probe in 0.28.25

TesmioLoader b0.3.7 replaces the virtual texel getter when `probe_texel=1`. COMRADE 0.28.24 rejected both resource textures and the gravel mask when the getter slot changed. COMRADE now checks the engine texture table, dimensions, and open, close, and write functions. It reads back the values with the verified engine export. [TesmioLoader texture probe](https://github.com/MaxLegend/TesmioLoader/blob/master/docs/01-architecture.md#virtual-table)

| Check | Result | Evidence |
| --- | --- | --- |
| Reported regression | Fail in 0.28.24 | On WRSR 1.1.1.13, Steam build 24922914, `build/deposit-report-0.28.24.log` records the probe hook. The ore and gravel writes failed in all four attempts. The last Jungle attempt used map seed `13658258215847494966`, with 18 planned iron patches as shown in the report. |
| Texture validation and write | Pass in a local check | The installed `C3DDLL64.dll` has the texture table at RVA `0x187BF0`. Its stock getter at RVA `0x19080` matches the original getter in the report log. `build/deposit-probe-check/check.cmd` confirmed that 0.28.24 kept the old texels with a wrapped getter and that 0.28.25 wrote both resource maps and the gravel mask with the stock or wrapped getter. It also checked unused components, the stock texel clear, and rejection of a different texture table, an incorrect size, and a changed setter. |
| Windows x64 Release build and launcher | Pass | `build.cmd`, `build/check_deposits.cmd`, and `build/check_launch_flow.cmd` passed. The DLL in `build/tesmio-deposit-probe/plugins` has SHA-256 `cd46317419f57a12d7ca11a9ba6c8e5a162ed233955100929d3a0a429048da49`. The launcher found WRSR 1.1.1.13. The test runtime keeps `probe_texel=1` and uses copies of the installed loader, configuration, and other DLL plugins. |
| Workshop work-in-progress DLL | Pass | `media_soviet/workshop_wip/3843110144/plugins/AdvancedMapGenerator.dll` matches the 0.28.25 Release build, SHA-256 `cd46317419f57a12d7ca11a9ba6c8e5a162ed233955100929d3a0a429048da49`. |
| In-game deposits and reload | Pending | Generate a disposable Jungle map with the test runtime. Compare the iron layer with the preview. Turn off coal and check that its layer is empty. Save to a new slot and reload. Check the ore and gravel write results in the test runtime log and compare the saved texture checksums with the logged values. |

### Early Start customs replacement in 0.28.26

| Check | Result | Evidence |
| --- | --- | --- |
| Extra customs houses in 0.28.25 | Fail | On WRSR 1.1.1.13, Steam build 24922914, `build/customs-report-installed-0.28.25.log` shows the three Early Start assets at the four stock land placement calls. The plugin skipped zero calls and reported zero extra land houses. The building list includes 18 Early Start land houses and the power check reports 14 extra connections. |
| Land asset match | Pass in a local check | `build/check_customs_dlc.cmd` checked all three base game land assets, all three Early Start land assets, and the mirror prefix. Both stock air assets, the power asset, and an unknown name failed the land match. The same check controls stock land placement and checks for extra houses. |
| In-game Early Start replacement | Pending | Generate with custom counts in an Early Start game. Check the preview layout and the log for zero extra land houses and power connections. Repeat with custom counts off to check stock placement. |

### Customs foundations in 0.28.26

Generator version 42 checks the change in height under each house and its power connection. The game can request grading when a sample differs from the placement height by more than 2 m. The planner uses a 1.5 m limit to allow for heightmap interpolation. It checks the foundation and the larger approach area. Earlier setup codes keep their saved generator version. Select **Use current generator** to use the new check with a saved setup.

| Check | Result | Evidence |
| --- | --- | --- |
| Missing Mountain spine house in 0.28.25 | Fail | WRSR 1.1.1.13, Steam build 24922914. `build/customs-report-0.28.25.log` shows a rejected Soviet large house at x=-8000 m, z=-2640 m. The installed log shows another rejection at x=-8000 m, z=-2880 m. Both returned status 10. The read-only check of the second save measured a placement height of 54.01 m and a change of up to 3.62 m within 70 m of the site in each axis. |
| Customs plan and terrain | Pass in local checks | With the saved terrain, `build/customs-foundation-check/check.cmd` found 11 of 11 sites at spacings of 1.5, 2, 2.5, and 3 km. The previous planner selected the rejected site in the test. The new planner excluded it in all four cases. The check also covered gentle slopes, repeated plans, matching heightmaps, and setup round trips with versions 41 and 42. `build/check_customs.cmd` passed the existing planner checks. |
| Preview and launch | Pass in a local check | `build/customs-foundation-check/check_panel.cmd` confirmed that the preview and generation use the same sites for versions 41 and 42. The older `build/check_sharing.cmd` assertion and `build/check_preview.cmd` link errors also occurred on the 0.28.25 baseline. |
| Windows x64 Release build | Pass | `build.cmd`, `build/check_launch_flow.cmd`, and `build/check_deposits.cmd` passed. The DLL in `build/tesmio-customs-preview/plugins` matches the 0.28.26 Release build. SHA-256 `1d75e1961cb905855e735ca879bbe07a2b8f3429af95665d8e4ef3cace381336`. The test launcher found WRSR 1.1.1.13. |
| Workshop work-in-progress DLL | Pass | `media_soviet/workshop_wip/3843110144/plugins/AdvancedMapGenerator.dll` matches the 0.28.26 Release build, SHA-256 `1d75e1961cb905855e735ca879bbe07a2b8f3429af95665d8e4ef3cace381336`. |
| In-game preview and placement | Pending | Start a 1920 Jungle game with Mountain spine and custom counts. Use seed `13658258215847494966`. In a saved setup, select **Use current generator**. Compare the preview with the map and check the power connections. Save to a new slot and check the layout after reload. |

### WRSR 1.2.0.9 and TesmioLoader 0.4.6 in 0.28.27

The installed game is WRSR 1.2.0.9, Steam build 26953348. The game executable has PE timestamp `0x6B05A574`, image size `0xAE9000`, and SHA-256 `3eb4649c01c6a4e01f86ace3bd8135d6359ec3774cf93e17ab69c0f1b65e6d28`. The loader log reports API 4. COMRADE uses its pinned API 4 header and keeps the native targets for the original game build. The generator and the setup code format use the existing map data identifiers. [TesmioLoader 0.4.6 release](https://github.com/MaxLegend/TesmioLoader/releases/tag/tesmioloader0.4.6)

| Check | Result | Evidence |
| --- | --- | --- |
| COMRADE 0.28.26 on the updated game | Fail | The installed loader log shows that 0.28.26 received API 4 and failed its WRSR 1.1.1.13 build check. |
| Native targets in 1.2.0.9 | Pass by executable inspection | `node build/compat-1.2.0.9/verify-native.cjs` checked the executable identity, menu and icon calls, DLC access flag, map path, initial buildings mode, loading phases, collision call, resource textures, customs placement and link pass, and engine exports. The stock Random Map path uses the same 600 m height scale and −120 m offset as the original build. |
| Local checks | Pass | `build/compat-1.2.0.9/check.cmd` checked biome access, terrain checks, stock paths, cancellation, retry, and ore and gravel writes with both game layouts. The texture check included the loader texel probe. `build/check_deposits.cmd`, `build/check_customs.cmd`, and `build/check_customs_dlc.cmd` passed. |
| Windows x64 Release build and package | Pass | `build.cmd` built 0.28.27. The DLL has the three TesmioLoader exports. The build, test runtime, and package copies have SHA-256 `9fabd6537a8519838874428b82c87bdeb67c7634f19bd3dcea4960986619513a`. The package is in `build/workshop-1.2.0.9`. The installer copied the DLL and updated it in a fixture with the 0.4.6 folder layout. The test configuration kept its hash. |
| Launcher version check | Pass | `build/tesmio-1.2.0.9/launcher-find.log` shows loader 0.4.6, game 1.2.0.9, and the test Workshop folder. The launcher returned 0 with version checks on. |
| Workshop work-in-progress DLL | Pass | `media_soviet/workshop_wip/3843110144/plugins/AdvancedMapGenerator.dll` matches the 0.28.27 Release build by SHA-256. |
| In-game menu, map, and customs | Pending | Use the test runtime below. Check menu entry, game settings, terrain, deposits, gravel, and customs counts and connections. Save to a new slot and reload. If the Biomes DLC is available, repeat with a DLC biome. |

Start Steam and close any game session. Run this command in PowerShell.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "D:\dev\wrsr-advanced-map-generator\Launch-Game.ps1" -GameDirectory "D:\SteamLibrary\steamapps\common\SovietRepublic" -RuntimeDirectory "D:\dev\wrsr-advanced-map-generator\build\tesmio-1.2.0.9"
```

1. Select **Custom Game**, **Random map**, and the check mark. Set the start year and select the next check mark.
2. On **Random Map Settings**, select **Don't build anything**. Open **Advanced Map Generator**.
3. Select **Mountain spine** and turn on a deposit type. On **Customs houses**, select **Set customs house counts** and request a house with road and rail access for each faction. Check that the preview shows both houses.
4. Select **Generate**. Compare the map with the preview. Check the selected start year and the terrain, deposits, gravel, and border connections.
5. Save in a new slot and reload. Check the terrain, deposits, and customs connections again. If the Biomes DLC is available, return to the main menu and generate a Jungle map.

Read `build/tesmio-1.2.0.9/tesmioloader.log` after the test. Check the plugin path and game build, then check the queue, heightmap, deposit and gravel write results, and the customs counts.

### Workshop description

- Pass. A text check of the COMRADE 0.28.27 Workshop description confirmed that the steps use launcher detection and omit the custom installer command.
- Pending. Automatic loading from a Steam subscription still needs an in-game check.

### Map generator button with Extra Tooltips in 0.28.28

| Check | Result | Evidence |
| --- | --- | --- |
| Missing button in 0.28.27 | Fail | WRSR 1.2.0.9, Steam build 26953348, TesmioLoader 0.4.6, and Extra Tooltips 1.25.0-dev. In `build/tesmio-menu-tooltips/reported-0.28.27.log`, the loader loads COMRADE from its Workshop item. COMRADE receives a DirectX frame. Extra Tooltips reports the Random Map Settings title at RVA `0x2946CE` with ID `0x9A90`. COMRADE does not report title detection or menu drawing. |
| Shared text lookup | Pass in a local check | Extra Tooltips calls the previous shared text lookup from its own DLL. This changes the caller address that COMRADE 0.28.27 checks. COMRADE 0.28.28 gives the checked title call its own slot and forwards the lookup through the shared import. `build/tesmio-menu-tooltips/check_title.cmd` passed with a stock lookup and with a wrapper installed before and after the COMRADE hook. It also checked that a wrong slot is rejected and an ordinary shared lookup cannot activate the button. |
| Windows x64 Release build | Pass | `build.cmd` built 0.28.28. The DLL in `build/tesmio-menu-tooltips/plugins` has SHA-256 `f3f99baF245a65a7e3d3b1832b5e6740060630d816c39dd86f56fb3dd73bfc73`. |
| Native targets and handoff | Pass in local checks | `node build/compat-1.2.0.9/verify-native.cjs` passed on the installed game. `build/compat-1.2.0.9/check.cmd` passed the launch and texture checks for both game layouts. |
| Test runtime detection | Pass | The launcher found WRSR 1.2.0.9 and all nine copied plugins, including Extra Tooltips and Earthworks. See `build/tesmio-menu-tooltips/launcher-find.log`. |
| Workshop work-in-progress DLL | Pass | `media_soviet/workshop_wip/3843110144/plugins/AdvancedMapGenerator.dll` matches the 0.28.28 Release build by SHA-256. |
| In-game button and map launch | Pass | On WRSR 1.2.0.9 and TesmioLoader 0.4.6, the 0.28.28 test and live logs show title detection, menu drawing, and panel opening with Extra Tooltips and Earthworks loaded. The test log also shows the panel closed with Back. The live log, `build/tesmio-menu-tooltips/live-0.28.28-jungle.log`, shows a Jungle Isthmus map for seed `6913779722456725458` queued at 19:00:26 and initialized at 19:03:14. The heightmap, deposits, and gravel checks passed. The planner found 6 of 10 requested customs houses. The game placed all 6 planned houses and paired all 6 power connections. |
| Save and reload | Pending | The live log shows write errors for the game's exit snapshot in `media_soviet/saved_last`. The 0.28.27 test log shows the same errors. The logs do not establish the cause. A save to a new slot and reload are still pending. |
