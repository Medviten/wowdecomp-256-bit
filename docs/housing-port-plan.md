# Housing and garrison port (from Kalibros's Esteria)

Started 2026-12-23. Source: Kalibros's `Kalibros-client` (wowdecomp fork) and `Kalibros-server` (EsteriaWoW) in
`D:\GitHub\References\Kalibros`. His design docs: `Kalibros-client/docs/housing/` (protocol.md is the wire format).
Housing first, garrisons after (garrisons open from housing's Neighborhood window). 256-bit flavour only for now.

## Decisions

- **Wire format kept as his** (opcodes 0x537-0x543 housing, 0x54A-0x54C garrison, `HousingWire.h` shared verbatim),
  so his later commits port without renumbering. Both ranges are free on our server and inside the client's
  `NUM_CUSTOM_MSG_TYPES`.
- **No Extension framework.** His client code registers through `ExtensionMgr`; ours calls the same five hooks
  directly (per-frame update, world render pass, map loaded/unloaded, logout, disconnect), like `Ui/Archaeology.cpp`.
  His ships code (`Shipyard.inl`, `DeckObjects`, Foundation) is left out.
- **Decor M2s load at runtime** through our existing retail layer (`CascSource` prepares any `retail/<FDID>.m2`).
  **WMO decor and house pieces** need his `RetailWmo.cpp` in `CascSource::Read` (ported). **Housing maps**
  (2735/2736 neighborhoods, 2783 interior) go through our offline map pipeline (wago_folder.py,
  cata_adt_to_wotlk.py, mop_assets.py), not his `RetailTerrain.cpp`.
- **DBC rows go into WHE modpak `dbc/` SQL**, never AC `*_dbc` tables: his SQL's `gameobjectdisplayinfo_dbc`,
  `spell_dbc`, `map_dbc`, `areatable_dbc`, ... rows are moved to F-181's dbc SQL.
- **Esteria-only dependencies stubbed**: `LegacyMgr` (no discounts, no credit), `PerkFx` probes, digital
  inventory/bank (shop stock from bags and bank only), world PvP (city watch escrow off). `CharacterRetailLook`
  exists on our server (retail races port).
- Server module: `D:\GitHub\Modules\mod-esteria-housing` (subtree split of his module, history kept), copied into
  `azerothcore-wotlk-256-bit/modules/` to build. Core hooks: `Handlers/EsteriaHousingHooks.h`, opcodes,
  `MapInstanced` instance picker, `HandleMirrorImageDataRequest`.
- WHE: F-181 housing, F-182 garrison. Everything off by default (`EsteriaHousing.Enable = 0`, CVar `housingEnabled`).

## Steps

1. Core hooks in azerothcore-wotlk-256-bit. **Done 2026-12-23** (syntax-checked on gai1gai1, not built).
2. Server module `D:\GitHub\Modules\mod-esteria-housing` (70 commits of his history). **Done 2026-12-23**: Esteria
   systems stubbed in `src/EsteriaCompat.h`, lockpicking off, body-shape packet dropped, `SMSG_RETAIL_LOOK` name;
   syntax-checked against our headers; his rules/rooms unit tests pass. The server now says HELLO at login
   (`OnPlayerLogin`): AC drops the connection on an opcode it has no handler for, and our client also plays on
   servers without housing, so the client sends nothing until it hears from one.
3. Client: `WoW/Source/Ui/Housing.cpp` (generated from his file by scratch `port_housing_client.py`: his framework
   calls swapped for ClientServices/FrameScript/EventRegister, ships cut), `HousingWire.h` (verbatim), events 727-734,
   hooks in GameUI (init/shutdown/leave world), GameUI_Scripts (Lua), WorldFrame (handles). Map loads are seen in the
   update tick from the loading screen. Engine bits from his commits: WMO game-object scale (d4540a71), WMO shader
   clamp (5714f6de), housing merchants with retail looks (db7d3cd4, minus body shapes), `RetailWmo` + BLP padding in
   CascSource. Addon: `WHE-common/AddOns/EsteriaHousing` (Social micro-button art stands in for his house icon).
4. Data: F-181 modpak (world SQL with ids checked against WHE, dbc SQL, maps 2735/2736/2783 terrain). **Done
   2026-12-27** (WHE bb3d2020, `tools/races/housing_port.py`): decor displays 134000-139999, spawn guids 15300001+,
   retail's zones with his flags, his loading screens 900-902; the character schema moved into the module's
   `data/sql/db-characters` (the realm builds apply only world SQL). Not deployed, untested.
5. Garrison: same shape (core hooks, module, client, F-182, DB2 loader, Draenor F-145 tie-in). **Ported 2026-12-27**:
   core hooks (azerothcore-wotlk-256-bit 45c974c6c: opcodes 0x54A-0x54C, owner-instance branch), module
   `D:\GitHub\Modules\mod-esteria-garrison` (his 7 commits + 13d8924: Retail frame, `kGarrisonFrameX/Y` 0, Draenor =
   F-145's 1116, Retail tiles 23,21 / 31,28, state sent at login, character schema in `data/sql/db-characters`), client
   `WoW/Source/Ui/Garrison.cpp` (CVar `garrisonEnabled`, event 735, sends gated on the server having spoken), F-182
   (`tools/races/garrison_port.py`: F-145's displays/zones used where shared, other clashes moved to 140000+/14000+;
   the six maps' tiles in WHE-common `patch-Garrison.MPQ`, his addon and Blizzard_GarrisonUI art in `AddOns/`).
   Not compiled, not deployed, untested.

## Open

- Data facts (his docs/housing/maps-recon.md): WDTs 2735 = 5660542 (210 tiles), 2736 = 5660543, 2783 = 5890928
  (25 flat tiles at z -2). His Map rows are instance type 1 with directories named by id, AreaTable 16105/16300/15524,
  loading screens 900-902: check them against our retail zone ports. His decor GameObjectDisplayInfo 60000-65999
  collides with F-161 Turtle World (51808-63187): shift +100000. His static spawn guids 9500000+ collide with F-161's:
  move to a free block under 0xFFFFFF (AC stops the world past it, see legion_world_port.py; 18100000 is too high), picked when the data is built. Template entries 9500000-9509999, creature displays 977500+, models 2290300+, item 9500200,
  spells 9500100-9500102 are free in WHE.
- Merchant body sliders don't show: our Unit_C has no body-shape apply for non-players.

- Retail decor assets: his docs say "dev-only until a distribution decision". Same question for us.
