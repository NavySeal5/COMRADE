# Project instructions for the next agent

Use ASD-STE100 for project instructions and user-facing text.

## Start here

- Read [IMPLEMENTATION_PLAN.md](IMPLEMENTATION_PLAN.md). It defines the requested features, design decisions, implementation order, and checks.
- Read [EVIDENCE.md](EVIDENCE.md) for the current implementation and test results. Continue from the first applicable step with work that remains.
- Keep this mod's source, build files, and test artifacts in this project folder. Use the installed game and Earthworks as reference material. Keep test maps separate from existing republics. Follow the current workspace permissions for any installation outside the project.

## Git commits

- Make a separate Git commit after you complete each implementation step or bug fix. Include the related evidence and record any checks that are pending.
- Before you commit, review the staged changes. Keep build outputs, test maps, and game logs out of Git.

## Local references

| Item | Location or version |
| --- | --- |
| WRSR game root | D:/SteamLibrary/steamapps/common/SovietRepublic |
| Installed WRSR version | 1.2.0.9, Steam build 26953348 |
| TesmioLoader config and log directory | D:/SteamLibrary/steamapps/common/SovietRepublic/tesmioloader |
| TesmioLoader plugin directory | D:/SteamLibrary/steamapps/common/SovietRepublic/tesmioloader/plugins |
| Installed TesmioLoader version | 0.4.6, API 4 |
| Blank landscape files | D:/SteamLibrary/steamapps/common/SovietRepublic/media_soviet/terrainblank |
| Earthworks overlay source | D:/SteamLibrary/steamapps/common/SovietRepublic/earthworks-mod/src/ui/overlay.cpp |
| Visual Studio | C:/Program Files/Microsoft Visual Studio/2022/Community |

MSVC, CMake, and Ninja are installed in Visual Studio Community 2022. Use its x64 developer environment. The tools may need that environment before they are available on PATH.

## Record evidence

Record a pass, a failure, or a pending result for each completed step. Record the tested build and evidence for each result. Treat the menu handoff, in-game map import, and automatic customs placement as open technical questions until their checks pass. If a game check is blocked, continue with the independent work in the plan and record the blocker.

Give the user the full PowerShell launch command and the actions to do in the game. The user does the in-game setup and tests. Read the local logs and other available output yourself after the user reports the result.
