# DarkArshyn/OpenJade — терең зерттеу және TMNT-ға қолдану

**Date:** 2026-11-14  
**Source:** https://github.com/DarkArshyn/OpenJade (GPL-3.0-or-later)  
**Commit studied:** `58f21d4 Investigate native actor lighting and render a frozen Prince head…` (2026-11-13), 29 commits

> Мақсат — DarkArshyn тәжірибесін TMNT-2007 Android портында **қайта пайдалану емес, үлгі ретінде** қолдану. Код көшірілмейді, лицензия бұзылмайды.

## 1. Жобаның жалпы сипаты

* **Мақсат:** Ubisoft Jade Engine-ді нөлден қайта жазу, бірінші кезекте **PoP: The Sands of Time (GOG PC)**. Ұзақ мерзімде PoP:WW, PoP:TT, Beyond Good & Evil қолдау жоспарда, бірақ қазір **тек PoP SoT** белсенді [README.md#Game compatibility](https://github.com/DarkArshyn/OpenJade/blob/main/README.md#game-compatibility).
* **Статус:** Windows-та **Rust + ash + Vulkan** меню-прототипі ғана — ойын ойналмайды. 50 3D объект, тұман/от эффектілері, жаңбыр, sky/moon, frozen Prince head үлгісі бар, бірақ кейіпкер басқаруы, катсцена, деңгей жүктеу жоқ [README.md#Current status](https://github.com/DarkArshyn/OpenJade/blob/main/README.md#current-status).
* **Әдіс:** құжатталған reverse engineering, AI көмегі адам бақылауында, әр нәтиже тестпен тексеріледі (python synthesis + Vulkan validation).

## 2. Milestones (DarkArshyn roadmap)

| Milestone | Criterion | Status | TMNT-ға сабақ |
|---|---|---|---|
| 1. BIG extraction | Сандық ID бойынша extract, bytes/ranges/hashes сақтау | Implemented, 42 checks, 2 real resources [README-dev.md#Roadmap](https://github.com/DarkArshyn/OpenJade/blob/main/README-dev.md#roadmap-and-milestones) | TMNT `turtles.bf` үшін дәл сол — **тек сандық ID, есімді ойлап таппау** |
| 2. Compression | POP LZO блоктарын тану, декомпрессия валидациясы | 3,302 resources differentially validated | `sound.big` TMNT-да LZO болуы мүмкін — тек байт тексерген соң декод жазу |
| 3. Menu textures/fonts | DDS/MFT декод, интерпретация тексеру | DDS ok, MFT atlas/metrics пайдаланылады, бірақ стиль толық емес | TMNT меню текстураларын да DDS/MFT гипотезамен, бірақ бөлек тексеру |
| 4. Screen behavior | Layout/colors/order құжаттау | MGM дәлелі + 17 скриншот, кей бөлігі реконструкция | TMNT менюін де оригинал скриншотпен салыстыру |
| 5. First rendered screen | Тәуелсіз кодпен UI + 3D рендер | Native detailed menu + 50 объект, texture filtering/mipmap/sRGB зерттелуде | TMNT үшін де бірінші қадам — **меню фонын** көрсету, толық ойын емес |
| 6. Interactive menu | Навигация, профиль, Camera02 | Native профиль/клавиатура binding, 9-сек Camera02 balcony | TMNT-да да Camera02 аналогын іздеу керек (Ghidra handler 30D4 секілді) |
| 7. Game systems | Scene/animation/collision/audio | Depth/texture/fog/scene blur бар, бірақ collision/audio/actor жоқ | TMNT-да да біртіндеп: resource loader → scene → character |
| 8. Native ports | Linux/macOS | Not started | Android үшін біздің `app/` фундаменті осы үлгіні қайталайды |

## 3. BIG v37 форматы — DarkArshyn нақты спецификациясы

`docs/formats/BIG.md` (2026-10-09) Swyter poptools BIG template + FulGerNet/pop-bf-lab `archives.py` дәлелімен:

| Offset | Мән |
|---|---|
| 0 | Signature `42 49 47 00` = `BIG\0` |
| 4 | UInt32 LE version — **тек 37 қабылданады** |
| 8 | UInt32 LE entry count |
| 32 | Capacity (table size) |
| 36 | 1 болуы керек |
| 52 | Index offset = 68 |
| 68 | Entry array: әрқайсысы `offset UInt32 + ID UInt32` (8 bytes) |
| Block offset | UInt32 stored length + payload bytes; PayloadOffset = BlockOffset+4 |
| Metadata table | `68 + 8*Capacity`, әр record 84 bytes: 0=raw size (high bit бөлек), 4/8/12/16=uninterpreted, 20=64-byte NUL-terminated name |

Есімдер **тек** non-empty, NUL-terminated, printable ASCII болса қабылданады; басқа жағдайда 64 raw bytes hex ретінде диагностикамен сақталады, жасанды filename ойлап табылмайды. Басқа BIG version немесе byte order — **refuse** [BIG.md](https://github.com/DarkArshyn/OpenJade/blob/main/docs/formats/BIG.md).

**TMNT-ға қатысы:** `panzi/bgebf` 68-byte header (`0x22`, `0x71003FF9`) BGE-ге тән, ал DarkArshyn BIG v37 — PoP SoT GOG-қа тән. Екеуі де Jade отбасы, бірақ **TMNT PC нұсқасы үшінші variant болуы мүмкін** (version, capacity, sally_bf.bms `0x24/0x2a/0x2b` параметрлері). Сондықтан TMNT-да да версияны қатаң тексеріп, сәйкес келмесе диагностика беру керек — дәл DarkArshyn contract сияқты.

## 4. Engine bootstrap — бізге үлгі

* **Платформа:** Rust workspace (`engine/`), `jade-viewer` Vulkan терезесі, textured square (checkerboard) + `--scene` decoded menu geometry [engine/README.md](https://github.com/DarkArshyn/OpenJade/blob/main/engine/README.md).
* **Үлгідегі фундамент:** біздің `app/` дәл сол жолды қайталады — ең алдымен **екі үшбұрышты textured квадрат** (red/green/blue/yellow бұрыштар), тереңдік, resize сақтау, 80-frame smoke test нөл validation error-мен. Тек содан кейін TMNT меню-scene қосу.
* **Mipmap/filtering:** `menu.leaf/trunk` үшін verified mipmap импорт, басқа текстураларда base image; `nearest|linear|trilinear` салыстыру, UI linear/base — біздің renderer-да да осындай параметрлер болады.
* **Prerequisites:** Rust 1.99.1 + MSVC + Vulkan SDK + glslc; бізде Kotlin + NDK r26 + CMake 3.22.1 — құралдар әртүрлі, бірақ smoke/validation философиясы бір.

## 5. Tool contract — біз көшіретін қағидалар

DarkArshyn екі read-only құрал ұсынады:

* `tools/Read-BIG.ps1` — Summary/HeaderHex/HeaderFields/Entries/Diagnostics, stream оқу, толық файлды memory-ге жүктемей, SHA256 бөлек; malformed header → error, invalid block/duplicate/overlap → диагностикамен қалдыру [BIG.md#Tool contract](https://github.com/DarkArshyn/OpenJade/blob/main/docs/formats/BIG.md#tool-contract).
* `tools/Extract-BIG.ps1` — тек ID бойынша бір entry, `StoredLength` байт көшіру, декомпрессиясыз, archive diagnostic болса extract-ке тыйым, output `XXXXXXXX.stored.bin`, verification hash+length [BIG.md#Stored extraction](https://github.com/DarkArshyn/OpenJade/blob/main/docs/formats/BIG.md#stored-extraction-contract).

**Біздің `tools/tmnt_bf_inspect.py` осы contract-ты қайталайды**, тек Python + TMNT-ға бейімделген: hexdump, BGEBF vs BIG v37 гипотезалары, диагностика, game data commit жоқ. Келесі қадамда TMNT-ға `Read-BIG` аналогын (JSON + CSV) қосамыз — сілтеме DarkArshyn LICENSE сақталып, тек идея/контракт алынады, код көшірілмейді.

## 6. Лицензия және шекара

* DarkArshyn/OpenJade — **GPL-3.0-or-later** [LICENSE](https://github.com/DarkArshyn/OpenJade/blob/main/LICENSE). Кодты тікелей көшіру GPL жұқтырады — біз **тек оқу, қайта жазу** жасаймыз.
* Game files — ешқашан репоға салынбайды, `game/TSoT-GOG` сияқты локал жол read-only [README-dev.md#Project layout](https://github.com/DarkArshyn/OpenJade/blob/main/README-dev.md#project-layout).
* Generative AI — адам бақылауында, тексерілген соң ғана commit [README.md](https://github.com/DarkArshyn/OpenJade/blob/main/README.md).

## 7. TMNT үшін келесі қадамдар (DarkArshyn ізімен)

1. `turtles.bf` үшін `Read-BIG` TMNT нұсқасын жазу: version 37? capacity? 52 offset 68? — нақты байтқа қарай, сәйкес келмесе диагностика.
2. `engine/` аналогы ретінде `app/src/main/cpp/renderer` құру — Vulkan textured quad smoke test (DarkArshyn `engine` bootstrap сияқты).
3. TMNT меню фонын 50 объект емес, 1-5 объектпен бастау — PoP меню-scene 40 объект/14,994 triangle үлгісі сияқты, бірақ TMNT дерегімен.

---
*Дереккөздер in-line сілтемелерде. Бұл құжат TMNT портын дайын деп мәлімдемейді — тек DarkArshyn зерттеу әдісін қазақша түсіндіреді.*
