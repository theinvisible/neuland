# Changelog

What changed between releases, newest first. The release workflow publishes the section of the version it builds and
refuses a version that has no section here (see `RELEASE.md`). Unreleased work goes under `[Unreleased]`. The
technical details are in the devlogs (`docs/devlog/`, German); this file says what a player notices.

## [Unreleased]

### Added

- **Neuland runs in the browser.** The whole game, without installing anything, in a current Chrome, Edge or Firefox on a computer with
  mouse and keyboard. Savegames and settings stay in the browser; deleting the data of the website deletes them too. While its tab is in
  the background the game pauses and saves.
- **A new, larger map: Wide Sea.** Ten islands on 768×768 tiles, slightly larger than those of "Neuland": six in the north for grain and
  sheep, four warm ones in the south, two of them with a native village. You find it under "New game".
  Up to six computer opponents fit into a match, seven without native villages; the other islands start empty.
- **Frame rate limit.** With VSync off, a slider under Settings → Display limits the frame rate, from 30 fps up to the refresh rate of
  your display. It starts at 60 fps, so the graphics card no longer runs at full load for frames nobody sees.
- **Computer opponents build shipyards.** On Normal and Hard, an opponent whose goods pile up in a colony while its home town runs out
  of them now builds a small shipyard and more ships for the route. If the first colony cannot supply the town, it founds a second one
  with a ship of its own.
- **Easy opponents settle a second island.** Once their town has grown they found one colony, later than the others. On a southern island
  they no longer stay with pioneers for the whole game, and in a long game they can reach citizens.

### Changed

- **Fields and pastures grow together.** Fields of the same kind side by side are now one field with rows running through, and pastures
  become one large pen with a single fence around it, open towards their farm. Scarecrows, butterflies and bumblebees appear only here
  and there, and the animals no longer all stand in the same place. You still select and demolish each tile on its own. Existing
  savegames get the new look as well.
- **The southern islands look southern.** Islands where tobacco, sugar cane and safflower grow have parched, straw-coloured ground with
  patches of bare earth, palms along the coast, umbrella pines, olive trees and cypresses inland, agaves and prickly pears, and
  sandstone mountains without snow. The yards of the houses are just as dry. Woodcutters fell palms there, and the minimap shows these islands in drier colours. Existing
  savegames get the new look as well; nothing about the rules has changed.
- **Computer opponents spread out over the islands.** For a colony they now look for an island nobody lives on, instead of all heading
  for the same one. If somebody else gets there first, their ship sails on to the next. Only when no suitable island is empty do they
  share, and then the one with the fewest settlements, which can also be yours.

### Fixed

- **Sliders and scroll bars no longer miss a quick tap.** A very short click, for example a tap on a touchpad at a low frame rate, was
  ignored. Now the slider jumps to that spot and the list scrolls by a page.
- **Computer opponents no longer found colonies they cannot use.** When several opponents settled the same warm island, the later ones
  sometimes put their trading post inside the area of somebody else. Not one building ever stood there, and their citizens waited for
  kites for the rest of the game. They now look for a coast with enough free land of their own, or for another island.
- **Computer opponents bring their ship home after a failed voyage.** It used to stay off the foreign coast for good, with its cargo on
  board. Now it returns and tries again after a while, and an island that was full or out of reach once gets another chance.
- **Computer opponents no longer save up for a colony they cannot found.** One that finds no free land overseas puts its wood and tools
  into the town at home instead of holding them back. Nor does it plan houses with wood that is just going on board its ship.

## [0.3.0] - 2026-12-20

Iron, coal and your own tools, new goods from smoked fish to kites and cigars, houses that tell you what they need,
stronger computer opponents and new orchestral music.

**Your savegames from 0.2.0 still load.** The needs of the houses have changed, though: distilleries wait for coal, tobacco
needs a cigar maker, and citizens shrink to 15 residents until they get kites. The game tells you so once when you load such
a game. Food in your stores, on carts and ships turns into fish; islands get their iron ore and, on the warm ones, safflower.
Version 0.2.0 cannot open savegames from this version.

### Added

- **Iron ore in the mountains.** Every island has one or two small deposits at the foot of its mountain range: rusty rock with lumps of
  ore, 100 units each. Point at one with the *Info* tab open to see what is left. Islands in existing savegames get their
  deposits when you load them.
- **Iron mine.** It digs out the deposit beside it, one unit of ore every 30 seconds, until nothing is left. An empty deposit never
  refills. While you place a mine the deposits light up, and it turns its back to the mountain by itself.
- **Charcoal burner.** It makes coal from the forest around it, like a woodcutter makes wood. A tree works for one of them only, whoever
  was there first; you can plant more forest in its range.
- **Make your own tools.** The smelter turns iron ore and coal into iron bars, the toolsmith turns those into tools. You no longer have
  to make do with the tools you start with. The four buildings of this chain cost no tools themselves.
- **Buildings to unlock.** Some buildings need a certain number of residents first: the whole tool chain opens at 50 settlers. Until then
  the build menu shows them greyed out with your progress. What is unlocked stays unlocked, even if people leave.
- **Smokehouse.** It smokes fish over wood: one fish and one log give two smoked fish every 48 seconds. It opens at 50 pioneers and
  takes its fish straight from the fishers, so build enough of them for your houses too. Pioneers need smoked fish to become settlers.
- **Alpaca farm and hatter.** Alpacas graze on pastures of their own around the alpaca farm, on every island. The hatter turns their
  wool into felt hats, which settlers want. All three open at 50 settlers.
- **Bread.** The bakery now bakes bread instead of food, and settlers and citizens want it besides fish. The hill village sells bread
  now.
- **Safflower.** A thistle with orange flowers that grows only on the warm islands, where tobacco and sugar cane grow. The
  safflower farm with its fields opens at 100 settlers; the dye works turns it into dyed cloth, and the kite maker turns that into kites. Warm islands in existing
  savegames get it when you load them.
- **Paper mill.** It turns wood into paper, one sheet every 20 seconds. It must stand by a river and turns its water wheel towards
  it by itself; it works at full speed with four river tiles nearby. It opens at 100 settlers.
- **Dye works.** Dyes cloth with safflower: one of each gives a dyed cloth every 20 seconds. Cloth comes from the cold islands,
  safflower from the warm ones, so one of them has to travel by ship. The dye works takes its cloth straight from the weaver,
  so build an extra weaver if your houses should not go short. It opens at 100 settlers.
- **Kite maker.** Builds kites from paper and dyed cloth, one every 24 seconds, on any island. It opens at 100 settlers.
- **Cigar maker.** Rolls 2 cigars from 2 tobacco and 1 paper every 60 seconds, enough for 200 residents, on any island. Tobacco
  grows only on the warm islands, so it travels by ship to where your paper is. It opens at 100 settlers. The coastal village
  sells cigars now instead of tobacco.

### Changed

- **New music and sounds.** The playlist is now six calm orchestral pieces of about three and a half minutes each, with
  strings, woodwinds, harp and a touch of lute and harpsichord. Sea, coast, forest, meadow, town and harbour sound new, so do
  all workshops, ships and the sounds for building, demolishing, errors and advancement (now a short horn fanfare).
- **Settlers advance with kites.** A full settler house needs kites to become a citizen house, and citizens need them to stay at
  25 residents. Kites take paper, cloth and safflower, so the way to citizens leads over a warm island. Alcohol and tobacco no
  longer let anyone advance.
- **Alcohol and cigars are extras.** Settlers and citizens take them if you have them: each makes room for 2 more residents, up
  to 19 settlers or 29 citizens in a house. Nobody leaves the tier or gets a warning sign for lacking them.
- **The distillery burns coal.** It makes 2 alcohol from 2 sugar cane and 1 coal every 48 seconds, enough for 250 residents. Build
  a charcoal burner near it or ship coal in.
- **Tobacco is a raw material.** Houses want cigars instead of tobacco. The tobacco farm grows the leaf as before; what a house
  already had in stock counts as cigars.
- **Long messages are shown in full.** A message that does not fit into the top bar now appears below it instead of being cut
  off.
- **Opponents sail for raw materials.** Normal and hard opponents build the kite chain at home and fetch the safflower from a
  colony, so they reach citizens again; they also grow tobacco overseas and roll cigars at home. Their ship now carries the
  tools, bricks and wood the colony still lacks on its way out. An opponent that starts on a warm island gets its cloth and
  bread from a colony where grain and wool grow. The easy opponent does not sail and never reaches citizens.
- **Opponents use their island better.** They keep a place free for the paper mill by the river and for the workshops of their
  chains, put up another market house before the land runs out, and no longer stop building houses while a workshop waits
  for tools or bricks.
- **The demo shows cigars.** Its colony grows tobacco and a cigar maker at home rolls it.
- **The safflower farm costs 2 tools and 4 bricks** besides gold and wood, like every new building from here on.
- **A tidier build menu.** Three buttons on top of the *Build* tab show one group at a time: infrastructure with housing, raw
  materials, processing. Keys `1`–`9` pick from the group that is open. Fields and pastures left the grid: when you place a farm,
  its field is selected next, so you can drag them out right away; the farm's *Info* tab still offers them later. Plant forest,
  clear forest, rotate, demolish and cancel now stay at the bottom of the tab, in view however long the list gets.
- **The minimap gives way in a low window.** It takes at most a quarter of the window height, so the tabs above it keep their
  room at 720 pixels and large text.
- **Every good counts.** Each good in a house's stock makes room for more people: fish for 5, cloth for 3 more, so a pioneer house
  is full with both. Settlers add bread, smoked fish and felt hats, up to 15. A missing good costs only its share of the residents,
  not the whole house, and a short gap costs nobody. Pioneers advance with smoked fish. A
  house falls back a tier only when its goods hold fewer people than the tier below.
- **More walkers.** A house sends one more walker for every 10 residents, so big houses keep their stocks up.
- **Chains open with your town.** The cloth chain opens at 20 pioneers, bread at 20 settlers, alcohol at 50 settlers, tobacco and
  the kite chain at 100 settlers.
- **Opponents follow the new rules.** They build smokehouses, alpaca farms and hatters, and more woodcutters and fishers, and they
  hardly ever fall back a tier.
- **Houses tell you what they need.** The house info shows each good with its icon, its stock and how many people it makes room
  for, a line like "13 of 15 residents · missing: Felt hats", and which good lets the house advance. The building info in the
  build menu lists what each tier wants.
- **A warning before a house falls back.** When a house is halfway to falling back a tier you get a message with the island and the
  missing goods, and the house info counts down the seconds and says why. The warning sign over a house now only shows while it
  loses people, not just because it is not full yet.
- **Stronger computer opponents.** They grow faster and get much larger on every level, reach their first settlers about six minutes
  earlier and almost never get stuck in the early game any more. *Hard* is no longer weaker than *normal*.
- **Opponents make their own tools.** On *normal* and *hard* they dig for iron when their tools run low, and clear the mine and its
  workshops away once the ore is gone.
- **Fish instead of food.** Fishers catch fish, two per trip, so one feeds twice as many people as before. A bakery bakes half as fast,
  enough for 250 residents. In older savegames the food in your stores, on carts and ships turns into fish when you load them.

### Fixed

- The easy opponent no longer builds stonemasons far from any mountain. Almost every easy opponent had one standing idle next to its
  market houses, costing upkeep and making no bricks; now its stonemasons all stand within reach of a mountain.
- On some maps the starting trading post stood on the shore of a lake inside the island, and the ship could not sail anywhere.
  Trading posts and piers now go to the open sea first.
- The building info said that tiles were "taken by older workshops" when a woodcutter, fisher or other workshop simply had more
  than it needed. It now counts only tiles another workshop really uses.

## [0.2.0] - 2026-12-16

A new landscape, better roads, and the whole game in English and German.

**Your savegames from 0.1.0 still load.** They keep their map, including its old mountains, and show it in the new look; start a new
game to see the mountain ranges. Their roads become dirt roads, on which carts are as fast as before. Version 0.1.0 cannot open
savegames from this version.


### Added

- **The whole game is now available in English and German.** It starts in the language of your operating system, or in
  English if there is no translation for it. Change it any time under *Settings → General → Language*.
- **Add your own language:** one JSON file in the `lang` folder next to your savegames folder is enough.
  `neuland --new-lang fr` creates a template, `neuland --check-lang fr` checks it. The guide is in
  `assets/lang/README.md`.
- **Stone roads.** Next to the dirt road there is now a paved one for 10 gold and a brick per tile. Carts and residents
  are 50 % faster on it and take the fastest way to their destination. Build it right over a dirt road to upgrade it;
  over a river it becomes a stone bridge. Computer opponents pave their busiest roads too (normal and hard).

### Changed

- **Mountain ranges:** every island now has one connected range with peaks, saddles, spurs and snowy ridges instead of many
  small hills. It is larger than the old mountains and lies to one side, so that a wide plain remains; most islands have grown
  a little to make room. Conifers climb its slopes.
- **Life in the coastal water:** the shallows are clear and turquoise now, with coral reefs, meadows of seagrass, giant clams, sea
  urchins and starfish. Water plants sway in the current, and sunlight dances over the sea floor.
- **Roads look natural:** they curve instead of turning at right angles and run right up to the buildings they serve. Dirt
  roads have wheel ruts, gravel and tufts of grass, stone roads are lined with kerb stones. Carts follow the curves.
- **The landscape is alive:** crisp grass with sunny and lush patches, flowers, bushes and stones; ferns, fallen trunks and
  mushrooms in the forest; rippled sand with shells, starfish and driftwood on the beach; crags and boulders in the mountains.
- **New trees:** fir, spruce, pine, oak, birch, linden and apple trees, each with a shape of its own, stand in groups; look
  for the rare copper beech and the dead tree.
- The number keys in the build menu have moved by one from the market house on (2 is now the stone road).
- While you drag a road, tiles you have no more material for are shown in red.
- The interface needs 60 MB less graphics memory, and changing the HUD size no longer adds 64 MB each time.

### Fixed

- Windows: the game and its setup now have an icon (start menu, desktop, taskbar and window).
- The interface no longer flickers between two sizes while you drag the *HUD size* slider; the new size applies when you
  let go.
- In rare cases the game could hang when quitting.

## [0.1.0] - 2026-12-15

The first test version, for Windows (setup) and Linux (Flatpak, package for Ubuntu 26.04).

### Game

- **Settle islands.** A settlement starts with a ship and a trading post (Kontor). Forest, mountains, rivers and
  fishing grounds decide what can be produced where. Several islands, optionally on a large map (512²).
- **Production chains** modelled on Anno 1602: wood, fish, grain → flour → food, wool → cloth, tobacco, sugar cane →
  alcohol, bricks from the stonemason. Carts collect the goods over roads and bridges.
- **Three population tiers:** pioneers, settlers, citizens. Each tier wants new goods and pays more taxes.
- **Upgrades:** trading post I–IV (more storage, more carts) and market house I–III, unlocked by your population.
- **Computer opponents** in three strengths that build, clear forest, trade and upgrade by the same rules as you.
- **Trade:** ships with trade routes (2 to 8 stops), a small shipyard, and native villages that trade over land.
- **Savegames** with names of your choice; F5 saves quickly, F9 loads.

### View and controls

- 3D view you can rotate and zoom freely, with shadows, water and coastline.
- Every building is a model with a playful animation. You can watch woodcutters and fishers at work.
- While you place a woodcutter, fisher or stonemason, a sign shows how efficient it would be at that spot.
- Settings for graphics, sound and keys (freely assignable); `H` shows the key overview.

### Known limitations

- This is a prototype: no ending, no campaign, no tutorial.
- The game's interface is in German only.
- Tools cannot be produced yet; there is only the supply you start with.
- The setup and the game are not signed, so Windows warns you on the first start (see the installation notes).
