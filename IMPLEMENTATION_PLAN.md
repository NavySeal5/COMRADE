# COMRADE — Central Office of Map Randomization, Administration, Districts, and Environment

Advanced random map generator for Workers & Resources: Soviet Republic.

## Goal and scope

Add a TesmioLoader plugin for Workers & Resources: Soviet Republic. Open the advanced panel from the stock **Random Map Settings** screen. Let the player set the map layout, inspect a small preview, and select **Generate** to start a playable map.

The first release targets empty maps at the stock random-map size. Offer the stock biomes available to the player when the integrations pass their checks. The stock game manages the preceding **Random Map** gameplay screen and applies its settings, including the start year and difficulty. The plugin supplies the map data. Populated maps and modded resources or customs houses are future work.

## Baseline and feasibility

- The original baseline is WRSR 1.1.1.13, Steam build 24922914, with TesmioLoader b0.3.7 and API 4. The compatibility test uses WRSR 1.2.0.9, Steam build 26953348, with TesmioLoader 0.4.6 and API 4. See [EVIDENCE.md](EVIDENCE.md) for the checks for each build. Confirm the installed versions before each test. Test each extra version before listing it as supported. [TesmioLoader releases](https://github.com/MaxLegend/TesmioLoader/releases)
- On the baseline, the stock blank landscape has a 2048 × 2048 heightmap and two 1024 × 1024 resource maps. Verify the DDS format, channel order, coordinate scale, and orientation with a test landscape. [Developer's heightmap guide](https://steamcommunity.com/sharedfiles/filedetails/?id=1835594235), [TesmioLoader deposit formats](https://github.com/MaxLegend/TesmioLoader/blob/master/docs/05-deposits.md)
- Earthworks provides an overlay example for DirectX 11. The Random Map menu entry, input capture before a world loads, and the new-game handoff still need in-game proof. Use an overlay as the first approach. [Earthworks Workshop page](https://steamcommunity.com/workshop/filedetails/?id=3839682596)
- The stock game generates working customs houses. The placement call, faction assignment, and road and rail connections still need in-game proof. [Customs house behavior](https://wiki.hoodedhorse.com/Workers_Resources_Soviet_Republic/Customs_House)

## Meaning of the controls

| Setting | Meaning |
| --- | --- |
| Landscape | General shape of the playable land. Start with **Rivers**. **Lake** uses the original layout. **Split mainland** keeps a wide, curved strait between two landmasses. **Archipelago** uses 7 to 20 land regions in Auto mode. A new preset sets starting water and coast values. |
| Island count | Target of 1 to 32 islands in **Archipelago**. **Auto** uses the seed to select the count. The warning icon shows the requested and actual count when they differ. |
| Offshore islands | Add 1 to 4 small islands in **Peninsula**. Set 0 for no islands. The seed sets their size, shape, and position. Their area counts toward the water coverage target. |
| Min island gap (km) | Minimum water gap between island regions, up to 3 km. **Auto** uses channel widths from the seed. Wide channels and small area limits can increase water coverage. |
| Water coverage (%) | Percentage of the surface inside the playable border below the water level. Each landscape has its own limits. In **Rivers** and **Mountain ranges**, this sets the percentage of the playable area covered by inland lakes. The map seed and river count control the rivers. |
| Coastal border (%) | Percentage of the playable perimeter that touches ocean water. **Lake** and earlier generator versions use a slider. The current generator uses the border shape of the selected preset. The water coverage tooltip shows both measurements. |
| Islands with land access | Target number of Archipelago islands with a land approach to the playable border. Each selected island gets one approach. The other islands stay offshore. Select zero for an offshore map. |
| Atoll land bridges | Number of land bridges from the ring to the playable border, from 0 to 4. |
| Delta arms | Number of river arms, from 1 to 6. The river starts at the land edge and flows to the open sea. |
| River count | Number of rivers, from 1 to 8. The map seed controls the direction and curve of each river. Rivers can cross. |
| River on valley floor | In **Rift valley**, add one river along the valley floor. The checkbox starts off. The beach slope controls set the bank angle. |
| Spine and rim controls | Set the height above the plain, width, and direction of the long axis. **Auto** selects the direction from the seed. Use **Deposits on the spine only** or **Deposits on the rim only** to keep full patches on raised ground. In **Mountain spine**, gravel can also appear on the plains. |
| Mountain ranges controls | Set 2 to 8 ranges, a maximum height of 40 to 440 m above the plain, a target width of 0.5 to 2.5 km, and a target length of 2 to 25 km along the ridge. The seed varies each ridge. Ranges can be shorter or narrower where space is limited. Use **Deposits on the ranges only** to keep full patches on the raised slopes of the ranges. |
| Mesa country controls | Set 0 to 3 rivers, 1 to 12 plateaus, and the maximum plateau height above the plain. The seed varies the footprint, height, and wall profile of the plateaus. |
| Rift valley controls | Set the floor width from 1 to 8 km, the nominal wall slope, and the maximum wall height above the floor. A lower angle gives a more gradual slope. The width and height vary along the valley. |
| Beach slope | **Fixed** uses one angle above and below the waterline. It starts at 13 degrees. **Varied** uses angles between the selected limits. The map seed controls changes along the shore. The angle controls accept 5 to 45 degrees. |
| Hill coverage (%) | Approximate share of ordinary land covered by irregular hill formations. The seed controls clusters of connected ridges, ravines, broad peaks, and sharp peaks. Set 0 for no added hills. Hills stay clear of the main landscape shape, water, and shores. |
| Rocky slope texture | Use the final game heightmap to find dry slopes of 24 degrees or more. Apply gravel to about 92 to 95% of those slopes and leave small gaps. This applies to every landscape. |
| Relief landform surfaces | **Mountain spine** keeps one main ridge with seed-based branches, peaks, saddles, and ravines. **Mountain ranges**, **Mesa country**, and **Rift valley** keep their main shapes and add the same seed-based surface relief. |
| Base ground height (m) | Set the height of flat ground above the water level from 2 to 100 m in whole metres. The default is 10 m. The generator adds 0.25 m. |
| Ground height variation (m) | Vary the elevation of ordinary dry ground by up to 30 m above or below the base height. Set 0 for flat plains. Blend the variation into the existing landforms, shores, and border approaches. |
| Deposit availability | An on or off switch for each stock deposit type. Start with coal, iron, oil, uranium, and bauxite. Add gravel through its terrain layer. |
| Deposit count | Target number of patches for each resource, from 1 to 20. Use the resource checkbox to turn off its deposits. |
| Deposit richness (%) | Deposit intensity for each type on a 0–100% scale. Check the in-game mine preview at known sample points. |
| Deposit density (%) | At 100%, the full patch has the selected richness. Lower density gives more variation within the patch. The selected richness is the maximum. |
| Deposit patch area (km²) | Target surface area of each patch for the selected type. Set both area limits from 0.05 to 2.00 km². Show the number and area of the patches that fit. Use a versioned default target count for each type. |
| Deposit spacing (km) | Minimum horizontal distance between planned patch centres of the same type. Keep same-type patches distinct. |
| Deposit border distance (km) | Minimum distance between the edge of a deposit patch and the playable border. Set this distance for each resource. |
| Customs house count and type | Enter counts by stock house type for each faction. The sum gives that faction's total. Identify each type by its name and verified road and rail connections. |
| Customs house spacing (km) | Minimum distance between houses along the same continuous faction border. Spread sites along eligible segments. Check footprints and access across all segments. |

Use the stock playable area and its border for map settings. Measure water coverage inside that area and coastal coverage on its perimeter. Place hills and deposits inside the area. Place customs houses on the stock border for each faction. Check the units against the game before setting ranges and defaults. List the supported ranges and tolerances in the project evidence after calibration. Use the terrain rules to find a layout within those ranges. When constraints conflict, show the achievable values or tell the player which settings to change. Keep the selected seed through this process. Allow a count of zero for either faction. Warn when the selected game mode needs road access and the layout has no usable road customs house.

## Landscape connections

- **Split mainland** uses the same shoreline profile at the border and in the interior. It keeps the strait open. **Isthmus** uses a continuous strip with coves and headlands on both shores. The seed places one to three small or medium islands along each shore. The islands follow the direction of the strip, with water between them and the shore.
- **Peninsula** has one land connection. The seed changes the position and width of the connection, the curve of the main body, and the length and width of the tip. The same profile shapes the connection and the interior coast.
- **Archipelago** uses the requested number of island connections where they fit. Set the width of each connection from the available island area. Round the island shores near the map corners. Keep the other islands offshore and report a shortage in the warning tooltip.
- **Atoll** keeps its lagoon and can connect to the border by land bridges. **Fjord** uses inlets with different widths, depths, curves, and branches. The side shores follow the landmass across the playable border. The seed sets the height and inland reach of the hills along the water. Some parts of the shore have steep faces. Other parts have low hills or open banks. **Hill coverage (%)** controls hills on ordinary land.
- **River delta** has an open sea side and an opposite land side with the river inlet. The seed varies the position of the forks and the curves of the arms.
- **Rivers** has land along the border between river mouths. Place inland lakes to meet the lake coverage target. A lake can join a river.
- **Mountain spine** has one high, continuous ridge with seed-based branches, peaks, saddles, and ravines. **Mesa country** has several flat-topped mesas with uneven rocky slopes. **Volcanic caldera** has a steep inner wall and a gentler outer slope. **Rift valley** has a low corridor between two raised blocks with varied peaks and ravines on the walls. Set hill coverage to add varied hills to ordinary land outside each main feature.
- **Mountain ranges** has ridges with different curves, widths, heights, peaks, and saddles. Ridges can cross. Each ridge stays inside the playable border. Select 0 to 3 rivers. Rivers can cross one another, cut through ridges, and join lakes.
- Hill formations work with every landscape. They add branching ridges, carved ravines, and varied peaks to ordinary land. Set **Hill coverage** to zero to keep those areas flat.
- The current generator adds seeded surface variation to **Mountain spine**, **Mountain ranges**, **Mesa country**, and **Rift valley**. Their main shapes stay recognizable.

## Left control panel design

The approved design is **Grouped panel**. Apply it to the left side of the Advanced Map Generator. Keep the map preview and legend beside the controls when space permits.

Use this order from top to bottom:

1. **Terrain**, **Deposits**, and **Customs houses** tabs.
2. On **Terrain**, show **Landscape** first and **Biome** second. Use one landscape selector. Group its choices into **Inland water**, **Coasts and islands**, and **Relief**. Keep the existing preset names and the current default.
3. Show **Landscape shape** open by default when the selected landscape has shape controls. Show only the controls that apply to the selected landscape and generator version. Omit this group when it has no controls.
4. Put water coverage, river controls, coastal border, and beach slope in **Water and shores**. Open this group by default when it is present and there is no **Landscape shape** group. Use **Lake coverage (%)** for **Rivers** and **Mountain ranges** when the setting controls only lakes. Show the fixed angle or the minimum and maximum angles for the selected beach slope mode. Keep the current conditions that determine when shore controls apply.
5. Put **Base ground height**, **Ground height variation**, and **Hill coverage** in **Ground**. Close this group by default. Keep the applicable hill controls for older generator versions.
6. Put **Seed and setup** below the tab content and close it by default. Keep the seed field, New seed, Copy seed, Paste seed, Copy setup, and Paste setup in this group. Show operation results where the player can read them.
7. Put **Back**, **Save and load setups**, and **Generate** in the footer. Use **Generate** as the primary action. Keep these actions accessible when the settings area scrolls.

Keep the current setting limits, defaults, preview updates, setup validation, and biome availability. Keep **Mainland** and **High basin** available through existing saved setups. When a setup uses one of these landscapes, show its name and applicable controls. Keep the existing **Use current generator** action for older setups. Preserve expanded groups during preview refreshes and ordinary field edits.

**Check.** Open the panel and verify the order and default group states. Switch between **Mountain spine**, **Mountain ranges**, **Archipelago**, and **Lake**. Verify that each shows its applicable controls. In **Rift valley**, turn the river on and off and verify that the beach slope controls follow the setting. Load a **High basin** setup and verify that the rim controls appear. Check keyboard navigation through the groups at the smallest supported window size. Verify that a seed edit and a setup load update the preview and that **Back** and **Generate** remain accessible. Record the tested build and the results in `EVIDENCE.md`.

## Generation, preview, and sharing rules

- Keep the generator independent of TesmioLoader and the game. Give it one validated setup. The setup contains the seed, biome, effective values of all map controls, generator version, and map data identifier. The map data identifier selects the stock map geometry, biome, border, and building data used for generation.
- Use a specified random number algorithm, stable iteration order, and stable placement tie-breaks. Derive separate random sequences for terrain, each deposit type, and customs houses. Use the same canonical terrain and feature coordinates for preview and generation.
- Define reproducibility for the same generator version, map data, and supported game build. Compare the terrain and deposit output data and the customs layout. Verify the locations, variants, and factions that the game actually placed. Save metadata is outside this comparison.
- Sample the layout on a small grid for the preview. Use an in-memory image and layout data. In the Random Map screen, build full-resolution game files and start a world only when the player selects **Generate**. Display elevation and water, with layers for deposits and customs houses. Include a legend for richness, factions, and road and rail access.
- Show planned counts and mark sites that require final game validation. Use one setup snapshot for each request. Discard obsolete results when settings change. Generate from the current setup and report any game placement failure that changes the planned layout.
- Accept an unsigned 64-bit seed as decimal text. Select a random map seed and random deposit seeds on first open. **New seed**, a different pasted seed, or a valid edit that changes the map seed also selects new deposit seeds. **Copy seed** copies the map seed as plain text. **Paste seed** refreshes the preview.
- **Copy setup** copies a single-line JSON text code. Include a format identifier, a format version, the generator version, the map data identifier, the seed as a decimal string, and all effective map settings. **Paste setup** validates the entire code before it changes any fields. Refresh the preview after a successful paste. Keep the current setup when validation fails. Give a specific error for an unsupported format, generator version, map data version, or biome.
- Select **Save and load setups** in the footer to open a small panel. Enter a name and select **Save setup** to store the same JSON code in `%LOCALAPPDATA%\COMRADE\Setups`. Saving with an existing name requires confirmation. Select a setup from the list to load or delete it. Deletion requires confirmation. Use the same checks as **Paste setup** when loading. Refresh the preview when the setup loads. Keep the current setup if the file cannot load.
- If a valid saved or pasted setup uses an unavailable DLC biome, offer **Load with Default** and **Cancel**. **Load with Default** changes the biome to Default, applies the other validated settings, and refreshes the preview. **Cancel** and Escape keep the current settings.

## Step 1. Set up the plugin and record the baseline

- Create an out-of-source Windows x64 CMake build with MSVC. Pin the matching Tesmio API header and record its source revision.
- Build a minimal plugin that logs its version, host API, and baseline check. Set up a separate generator target for later offline tests.
- Record the stock Random Map menu flow and the map inputs to world creation. Prepare a disposable landscape with an obvious terrain feature.
- Record the build commands, installed versions, and observations in a project evidence file.

**Check.** The plugin builds from the workspace. TesmioLoader logs its initialization in a disposable game session. Record the build result and the game result separately.

## Step 2. Prove menu entry and map handoff

- Open a minimal panel from **Random Map Settings**. The check mark on the **Random Map** game options screen opens **Random Map Settings**. Test opening, closing, mouse and keyboard input, Back, Escape, and returning from a game. Block input to the stock screen while the panel has focus.
- Use the stock new-game flow to open the disposable landscape. Verify that the visible terrain feature identifies the intended landscape. Check that the game still applies the options selected on its gameplay screen.
- Check native hook targets before activation. Disable the affected integration if validation fails, and let the stock menu continue to work.

**Check.** Open the panel before any world loads. Start the intended test landscape, return to the main menu, and repeat. If the handoff fails, record the exact failure and use Landscape Editor import to continue the offline and terrain work. Keep the menu check pending.

## Step 3. Prove terrain generation and the small preview

- Implement seeded terrain for one biome. Calibrate height, water level, and map coordinates with the Landscape Editor. Use the game path that initializes terrain before it places world objects.
- Implement water, coastal border, and hill controls. Sample the same terrain for the menu preview. Keep the preview and final generation off the UI thread during normal use.
- Add a heightmap export for Landscape Editor tests. Check that the game initializes collision and permits road and building placement on the new terrain.

**Check.** Confirm that a preview creates no map files and loads no world. Compare terrain output from the same setup after a restart. Use feasible inland and coastal reference setups with measured water targets. Compare hill coverage at zero and positive values across the landscapes.

## Step 4. Prove customs house placement

- Test the stock random generator or Landscape Editor placement path with one road customs house on level land for each faction. Confirm which inputs control type, position, direction, and faction.
- Connect roads, trade in the correct currencies, and save and reload. Repeat with a road-and-rail type and test a rail connection.
- If automatic placement is unresolved, use manual editor placement to test terrain and deposits. Keep the automatic placement check pending.

**Check.** An automatically generated empty map has working road customs houses on both sides. A verified road-and-rail variant retains its connections after reload.

## Step 5. Generate deposits and gravel

- Place a deposit at a known location. Verify its resource channel, position, and richness in the minimap and mine preview.
- Generate the five texture-based deposits with the defined settings. Keep patches and their margins on dry land. Permit deposits on slopes. Add gravel through the terrain material layer and verify quarry placement.
- Add a **Randomize** button for deposit settings. Give lower counts, areas, spacing, and Hard Steel gaps a higher probability. Give each richness value the same probability. Keep each resource checkbox and border distance.
- Use **Reroll** to select a new random seed for one resource. The same map seed, resource seed, and settings give the same deposit layout.

**Check.** Verify one repeatable reference layout after save and reload. Disable one type and confirm its absence. Change richness, area, and spacing in separate tests. Check gravel with the quarry tool.

## Step 6. Add per-faction customs controls

- On first open, enable custom counts if the game build supports them. Select zero to two houses per type and request at least one house per faction.
- Generate candidate sites from the stock faction borders. Check terrain height, slope, footprint, orientation, and connector clearance for the requested type.
- Select sites in a stable order. Report the requested and planned counts by type and faction. Show a shortage before launch. Let the player use the available sites with the current setup or edit the settings.
- Check the committed placements against the plan before the game presents the map as complete. Report a failed or missing placement with its faction and type.

**Check.** Test unequal faction counts, a count of zero, and multiple house types. Verify spacing and faction trade in the loaded game. Test a steep or wet border that leaves too few valid sites.

## Step 7. Finish the preview

- Add the deposit and customs house layers and their legend. Record water and coast measurements in the log. Show deposit and customs counts in the legend.
- Refresh the preview when the panel opens or a map setting changes. Wait until the player releases a slider or completes a text edit.
- Show a warning icon when terrain targets are missed or the customs plan needs approval. Show missed targets, customs shortages, and factions without road access on hover.
- Check terrain orientation and layer alignment. Handle repeated requests, rapid settings changes, and return to the main menu while a preview is running.

**Check.** Compare the preview and loaded map for coastline, hill regions, deposit locations, and customs sites. Check that a newer request takes priority over a preview in progress. Verify that the preview stops before full-resolution generation and creates no game files.

## Step 8. Add clipboard sharing

- Implement and validate both text formats. Include every effective generator setting in the setup code. Apply a complete validated setup in one operation.
- Add the seed and setup controls to the panel. Show success and validation messages close to the controls.

**Check.** Paste a different seed and check that the deposit seeds change. Check that the other map settings keep their values. Paste a setup after a restart and compare the preview and generated layout with the original. Check an invalid seed, a malformed setup, an unsupported version, and an unavailable biome.

## Step 9. Complete the new-game flow

- Group the controls under **Terrain**, **Deposits**, and **Customs houses**. Show units and measured results. Verify each supported stock biome with its terrain materials and water settings.
- Supply the generated map through the stock new-game flow. Let the game apply the gameplay settings from its own screen. If the handoff uses map files, write them to a unique temporary directory that the game can load. Manage only the temporary files the plugin owns.
- Handle cancel, generation failure, and return to the menu. Show a clear error when a generated map cannot start. Allow a retry with the same settings.

**Check.** Start a playable empty map from the advanced screen. Confirm the preview, selected biome, and gameplay options match the loaded world. Test a second biome if available. Cancel a generation and confirm a retry succeeds.

## Step 10. Verify and package the release

- Verify reference setup codes and output across restarts. Test an inland map, a coastal map, a flat map, and a steep map with limited border access.
- Confirm save and reload with the plugin. Test save portability without it and document the result. Check coexistence with Earthworks when both plugins are installed.
- Verify each supported game and loader combination. Package the DLL with install, uninstall, compatibility, and known-limit instructions.

**Check.** A player can install the mod, open it through Random Map, preview and generate a world, and reload the save. The release notes identify the tested builds and any known limits.
