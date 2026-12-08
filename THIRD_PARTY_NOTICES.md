# Third-party notices

ap-astroneer is MIT licensed (see [LICENSE](LICENSE)). It includes or redistributes:

| Component | Where | License |
|---|---|---|
| [nlohmann/json](https://github.com/nlohmann/json) 3.12.0 | `mod/ue4ss/third_party/nlohmann/` | MIT, © 2013-2025 Niels Lohmann |
| [miniz](https://github.com/richgel999/miniz) 3.0.2 | `mod/ue4ss/third_party/miniz/` | MIT, © 2013-2014 RAD Game Tools and Valve Software, © 2010-2014 Rich Geldreich and Tenacious Software LLC (`mod/ue4ss/third_party/miniz/LICENSE`) |
| Archipelago logo (`ap_unimportant.png` from the Factorio integration) | `mod/assets/T_ArchipelagoLogo.png` and the cooked .pak | MIT, © 2017 LLCoolDave, © 2025 Berserker66, © 2022 CaitSith2, © 2021 LegendaryLinux ([Archipelago](https://github.com/ArchipelagoMW/Archipelago)) |
| [RE-UE4SS](https://github.com/UE4SS-RE/RE-UE4SS) v4.0.0 | bundled in release zips (`ue4ss/`, its `LICENSE` included) | MIT, © 2022 Narknon |

Not included, but needed to build:
- The RE-UE4SS v4.0.0 source (headers) and its header dependencies (fmt, Dear ImGui,
  ImGuiColorTextEdit, Zydis/Zycore), fetched by `make ue4ss-sdk` under their own licenses.
- Unreal Engine 4.27.2 (Unreal Engine EULA) and the [AstroTechies ModdingKit](https://github.com/AstroTechies/ModdingKit),
  only to rebuild the .pak assets. `mod/editor/moddingkit.patch` and `tools/setup_moddingkit.py`
  describe our changes to the ModdingKit.

Astroneer is a trademark of System Era Softworks. This project is not affiliated with or endorsed by
System Era Softworks or the Archipelago project.
