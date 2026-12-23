# Glossary for Vietnamese, `vi`

`glossary.json` beside this file holds all 948 names and terms. Use its forms exactly, and use the same word inside
every longer name ("Knight Trainer" = "Sư Phụ Hiệp Sĩ"). These are the rules behind it.

## Register and tone

- Address the player naturally as **bạn** in UI, system messages, tooltips and neutral dialogue ("Nói chuyện với {Npc}",
  "Quay lại bất cứ lúc nào"). In character dialogue, NPCs may use warm, vivid Vietnamese pronouns that fit their age
  and role (**ta – cháu / cậu / cô / ngươi** for elders, guards or rough characters; **tôi – bạn** for merchants and
  townsfolk), while keeping the tone cosy, witty and grounded.
- Keep the humour: the swindler's patter, Granny Tibbet's small chores, and the casual MMO chat of simulated
  adventurers (e.g. `BÁN` / `MUA`, `tìm tổ đội`, `về ngay`, `gg`, `afk`, `wipe`, `buff`).

## Names

- **People's names stay exactly as written**, bynames too: Hegga Roadmender, Hobrek Twice-Fed, Bolka Softhammer.
  The AI players' names stay as typed, playful ones included (Applecart, Sir Loaf, Granny Ordra, Uncle Brakk).
- **Only a word of address in front of a villager's name is translated:** Granny Tibbet = **Bà Tibbet**, Old Jhaveth =
  **Ông già Jhaveth**, Old Wystan Rudge = **Ông già Wystan Rudge**, Foreman Brugga = **Đốc công Brugga**.
- **Named animals are translated** (they are not people): Moss = **Rêu** (the hind), Clover = **Cỏ Ba Lá** (the cart
  horse), Bramble = **Gai Rừng** (the ewe), Burr = **Ké Gai** (the dog). Named beasts too: Old Brasscrest = **Mào Đồng
  Già**, Grandmother Tusk = **Nanh Bà**, Cragback = **Lưng Đá**.
- **Titles and roles are translated naturally:** Trưởng Làng Trảng Bình Minh, Chủ Quán Trọ, Thợ Rèn, Thợ May, Sư Phụ
  Hiệp Sĩ, Người Thắp Đèn, Vệ Binh Cổng Vương Đỉnh.
- A person's name inside a place or item stays as written: Chuồng Ngựa Oswin, Lò Rèn Softhammer, Vườn Bà Tibbet, Đai
  Lưng Lampbearer.
- "Oldcraft" and the game title "World of Oldcraft: The Broken Sky" stay recognisable; the world term "the broken sky"
  is **bầu trời vỡ**.

## Classes, races, silver, plurals

- **Classes:** Hiệp Sĩ (Knight), Cung Thủ (Archer), Pháp Sư (Mage), Y Sư (Mender), Thích Khách (Skirmisher).
- **Races:** Tinh Linh Ánh Sáng (Light Elf), Tinh Linh Bóng Tối (Dark Elf), Con Người (Human), Orc (Orc), Long Nhân
  (Draconid), Chiến Trư (War Pig). In running text use lowercase where natural ("người Orc ở Vương Đỉnh", "các tinh
  linh ánh sáng").
- **Silver** is **bạc** ("{Silver} bạc", "Bạn nhận được {Silver} bạc.").
- **Damage kinds:** `{Min} - {Max} sát thương {Kind}` -> sát thương **chém / đập / xuyên / phù văn / đá / ánh sáng**.
- **Plural forms (CLDR `vi`):** Vietnamese has a single `other` cardinal plural form. Every `|plural(...)` block must
  use `other=...` only (e.g. `{Seconds} {Seconds}|plural(other=giây)`, `{Count} {Count}|plural(other=thành viên)`).
- **Player titles:** `{name} vùng Tầm Nhìn Xa`, `{name}, Bạn Của Đội Tuần Tra`, `Người Thắp Đèn {name}`, `{name} Cưỡi
  Gió`, `{name} xứ Trảng Bình Minh`.

## Key words

| English | Vietnamese | English | Vietnamese |
|---|---|---|---|
| Knight / Archer / Mage | Hiệp Sĩ / Cung Thủ / Pháp Sư | Mender / Skirmisher | Y Sư / Thích Khách |
| Light Elf / Dark Elf | Tinh Linh Ánh Sáng / Tinh Linh Bóng Tối | Human / Orc | Con Người / Orc |
| Draconid / War Pig | Long Nhân / Chiến Trư | silver / guild | bạc / bang hội |
| Dawnglade | Trảng Bình Minh | Highcrown | Vương Đỉnh |
| the Riftway | Đường Khe Nứt | the Skysteps | Thang Trời |
| the Great Fall (the Fall) | Đại Thác (Thác Lớn) | the Rift / the Plateau | Khe Nứt / Cao Nguyên |
| Kestrel Watch | Đài Chim Cắt | the Crownwater | Sông Vương Thủy |
| Sheafton / Hewnwood / Fleecefold | Thôn Bó Lúa / Thôn Đốn Gỗ / Thôn Lông Cừu | Rimside Camp | Trại Ven Bờ |
| Lamplighters' Camp | Trại Thợ Thắp Đèn | The Sixth Chair | Quán Ghế Thứ Sáu |
| The Bannerhouse | Nhà Cờ Hiệu | Valley Gate / West Gate | Cổng Thung Lũng / Cổng Tây |
| the Watch | Đội Tuần Tra | the Rimcutters | Bọn Đục Vực |
| riding horse / white stag | ngựa cưỡi / hươu trắng | war boar / wyrmling | lợn rừng chiến / rồng con |
| dusk lizard / rift strider | thằn lằn hoàng hôn / thú sải Khe Nứt | notice board | bảng thông báo |
| the broken sky / the break | bầu trời vỡ / biến cố vỡ trời | runestone / floating rock | đá phù văn / đá lơ lửng |
| skyship / glider | khí thuyền / dù lượn | sky shard | mảnh trời |

Guilds: Năm Bàn Tay, Khách Quen Ghế Thứ Sáu, Kỵ Sĩ Khe Nứt, Đèn Lồng Thang Trời, Hội Bánh Nóng, Người Giữ Đài Lửa,
Người Ngắm Tháp Nhọn, Nanh và Lông Vũ, Vảy Chân Thật, Đáp Đất Êm Ái.

## One English word, one Vietnamese word

Dawn = **Bình Minh** · Glade = **Trảng** · Rift = **Khe Nứt** · Rim, Rimside = **Ven Bờ** (Rimcutter = **Đục Vực**) ·
Crown = **Vương** (Vương Đỉnh, Vương Thủy) · Kestrel = **Chim Cắt** · Lantern = **đèn lồng** · Lamp = **đèn**,
Lamplighter = **Thợ Thắp Đèn / Người Thắp Đèn** · Wyrm = **rồng**, wyrmling = **rồng con** · Sky = **trời** · Steps =
**Thang / Bậc** · Shard = **mảnh** · Crag = **mỏm đá** · Dusk = **hoàng hôn** · Strider = **thú sải** · Driftstone =
**đá trôi** · Watch = **Đội Tuần Tra**, watchman = **lính tuần**, watchtower = **tháp canh** · Road Warden = **Tuần Lộ**
· Reeve = **Trưởng Làng** · Beacon = **đài lửa** · Fall = **Thác** · Green = **Bãi Cỏ** · Copse = **Rừng Nhỏ** · Feller
= **thợ đốn gỗ** · Tusk = **nanh** · hide = **da**, pelt = **bộ lông** · Draught = **thuốc uống** · Ember = **than hồng**
· Tide = **thủy triều** · Frostbloom = **Hoa Sương Giá** · Ashhorn = **Sừng Tro** · Nightvane = **Cánh Đêm** ·
Brasscrest = **Mào Đồng**.

## Common game words

- **Fighting:** health = **máu**, greatest health = **máu tối đa** · cooldown = **hồi chiêu** ("Hồi chiêu 60 giây") ·
  charge = **xung phong / lượt dùng** · critical hit = **đòn chí mạng** · stun / hold / slow = **choáng / trói chân /
  làm chậm** · friends = **đồng minh** · "You are dead" = **"Bạn đã ngã xuống"**
- **Bag and trade:** bag = **túi** ("Túi của bạn đã đầy") · pack = **ba lô** · bag slot = **ô túi** · trader = **thương
  nhân** · wares, goods = **hàng hóa** · loot = **chiến lợi phẩm** · keepsake = **vật kỷ niệm** · purse = **túi tiền**
- **Quests and trainers:** quest = **nhiệm vụ** · quest log = **nhật ký nhiệm vụ** · quest item = **vật phẩm nhiệm vụ**
  · notice = **thông báo** · trainer = **sư phụ**, class trainer = **sư phụ lớp nhân vật** · talent = **thiên phú** ·
  rank = **bậc** · branch/way = **nhánh** · Race ability = **Kỹ năng chủng tộc** · Trait of the race = **Đặc tính chủng
  tộc**
- **Guilds and chat:** guild ledger = **sổ bang hội** · guild hall = **hội quán** · emote = **biểu cảm** · whisper =
  **thì thầm** · party, group = **tổ đội** · channels **Nói / Khu vực / Bang hội / Tổ đội / Thì thầm / Hệ thống / Biểu
  cảm** · AI chat: WTS / WTB = **BÁN / MUA**, LFG = **tìm nhóm**, prices "3b", keep `gg`, `afk`, `wipe`, `buff`.
- **UI fit:** Keep toast strings, item names, quest titles and place banners concise so nothing clips in `hud.toast`,
  `hud.banner` or `hud.minimap`.
