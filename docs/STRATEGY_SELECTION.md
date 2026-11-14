# Стратегия таңдауы — барлық OpenJade және балама тәсілдерді салыстыру

**Date:** 2026-11-14  
**Question:** *Басқа да OpenJade және басқа тәсілдерді зерттеп ең жақсысын таңда немесе біріктір*  
**Branch:** `arena/b0361431-tmnt-2007-android-port` — active  
**Constraint:** native ARM64 APK, no Wine/Winlator, legal (no game data in repo)

> Бұл құжат `ARCHITECTURE.md` шешімін толықтырады. Ешқандай TMNT порты дайын деп мәлімдемейді.

## 1. Қарастырылған 5 кандидат

| # | Жоба | Лицензия | Мақсат | Android | Статус |
|---|---|---|---|---|---|
| 1 | **DarkArshyn/OpenJade** [GitHub](https://github.com/DarkArshyn/OpenJade) | GPL-3.0-or-later | PoP SoT GOG PC Jade reimplementation | Жоқ (Windows Rust+Vulkan) | Меню прототип: 50 объект, fog/rain, frozen head, ойналмайды, 29 commits, 2026-11-13 active |
| 2 | **dekamaru/openjade** [GitHub](https://github.com/dekamaru/openjade) | LICENSE файлы жоқ (repo-да тек README/.gitignore/tools), distribution — proprietary drop-in; use as reference only, not fork | PoP трилогия (SoT/WW/TT) native implementation | **Иә** — `openjade-arm64.apk` 13.6 MB, Vulkan, Adreno+Mali, custom drivers [Release experimental-android](https://github.com/dekamaru/openjade/releases/tag/experimental-android) | 1.0.0 + experimental-android, 60+ FPS, OpenAL, faster loading |
| 3 | **FulGerNet/pop-bf-lab** [GitHub](https://github.com/theLlamaNet/pop-bf-lab) / [FulGerNet/pop-bf-lab](https://github.com/FulGerNet/pop-bf-lab) | MIT (ашық) | PoP BF/BIN BigFile editor, OVA, mesh/texture swap, LZO | Жоқ (Python Tkinter Windows) | 46 commits, 2026-09-27 active |
| 4 | **panzi/bgebf** [GitHub](https://github.com/panzi/bgebf) | BSD | BGE BF extraction (BIG\0) | Жоқ (Python 2.7/3) | 8 commits, spec via bfbs.c/hcs64 |
| 5 | **FulGerNet/rePOP (reSOT)** [GitHub](https://github.com/FulGerNet/rePOP) | MIT (integration only, generated C ≠ MIT) | Xbox PoP SoT static recompilation → Windows+Android Vulkan | **Иә** — one APK `com.fulger.resot`, Vulkan SDL GPU, touch [GitHub](https://github.com/FulGerNet/rePOP) | v0.5.0 completable, Android 10+ arm64, per-device FPS logs |

Жанама: `sally_bf.bms` (RetingencyPlan), `bgebf.py` header — жоғарыдағылардың дереккөзі.

## 2. Салыстыру матрицасы

| Критерий | DarkArshyn (1) | dekamaru (2) | pop-bf-lab (3) | bgebf (4) | rePOP (5) |
|---|---|---|---|---|---|
| **Лицензия қауіпсіздігі** | GPL — код көшіру жұқтырады, тек оқу | Лицензия жоқ — fork ету қауіпті, тек үлгі | MIT — қауіпсіз | BSD — қауіпсіз | MIT integration, бірақ generated C derived |
| **Android ARM64 дайындығы** | Жоқ, бірақ engine bootstrap үлгісі тамаша (Rust ash Vulkan, smoke tests) [engine/README.md](https://github.com/DarkArshyn/OpenJade/blob/main/engine/README.md) | **Ең жоғары** — real APK, Vulkan orientation fix, Mali support `2faf5e37`, per-game resolution/driver/frame limit [experimental-android](https://github.com/dekamaru/openjade/releases/tag/experimental-android) | Жоқ | Жоқ | **Жоғары** — one APK, launcher+ISO installer, touch, FPS panel, бірақ Xbox XBE ғана |
| **TMNT (2007) PC үйлесімділігі** | Жоқ — PoP SoT GOG ғана, бірақ BIG v37 spec + tool contract нақты [BIG.md](https://github.com/DarkArshyn/OpenJade/blob/main/docs/formats/BIG.md) | Жоқ — PoP трилогия, TMNT list-те жоқ | TMNT PC тізімде бар (sally_bf.bms Jade отбасы), бірақ PC variant бөлек | BGE BF spec (`0x22`, `0x71003FF9`) — TMNT-ға гипотеза | Жоқ — Xbox PE емес, PC D3D9 SecuROM бар |
| **Mali/Adreno** | Vulkan validation AMD RX 9070 XT ғана, басқа GPU unverified | Mali қолдауы қосылды, custom drivers, Vulkan frame pacing fix | — | — | Mali-G57/G710/G78 SPIR-V issue, shader rebuild керек |
| **Өнімділік дәлелі** | 80-frame smoke, zero validation errors, 40 objects/14,994 tris | 60+ FPS frame-rate-independent, faster loading, hold-to-skip .BIK→.mp4 | — | — | 302 timing windows median 146 FPS (retail), Android sustained perf pending |
| **Қолдау/жаңару** | Active (2026-11-13), observations/docs/decisions бөлек | Active (149 stars, Discord) | Active | 8 commits, stable | Active v0.5.0 |

## 3. Әр тәсілдің TMNT-ға күшті/әлсіз жақтары

### 1) DarkArshyn — зерттеу стандарты
*Күшті:* BIG v37 bounded index, диагностика, overlap detection, синтетикалық тест 3,302 resources, DDS/MFT, fog/rain, frozen head lighting — **дәлелге негізделген** reverse engineering. Біздің `tools/tmnt_bf_inspect.py` осы contract-ты көшірді.
*Әлсіз:* Windows-only, ойналмайды, GPL — TMNT Android-ды осыдан тікелей шығаруға болмайды.

### 2) dekamaru — өндірістік Android runtime
*Күшті:* Нақты Android APK, Vulkan perf fixes (shoulders jitter, hall frame skip, low-FPS cutscene), Mali + custom drivers, per-game settings, crash report. TMNT-ға **activity/launcher/JNI/Vulkan init** үлгісі.
*Әлсіз:* PoP-ға қатталған, TMNT resource-ын оқымайды; лицензиясы бұлыңғыр — fork емес, study only.

### 3) pop-bf-lab — BF зертханасы
*Күшті:* OVA 12-byte var, 30-byte name table, 100k entry BF, LZO decompress, mesh/texture swap, binary diff — TMNT BF-ны жылдам қарау үшін Python GUI.
*Әлсіз:* Windows Python, PoP SoT/WW/TT-ға оптимизация, TMNT variant-ын бөлек тексеру керек.

### 4) bgebf — спецификация көзі
*Күшті:* Қысқа BSD spec (68-byte header) — `tmnt_bf_inspect.py` BGEBF branch негізі.
*Әлсіз:* Тек BGE, TMNT variant емес.

### 5) rePOP — static recompilation proof
*Күшті:* Xbox→Android Vulkan дәлелденді, touch + installer + validation дисциплинасы үлгі.
*Әлсіз:* TMNT PC — x86 PE + D3D9 + SecuROM, Xbox XBE емес; Windows API shim үлкен, legal derived code мәселесі.

## 4. Шешім: біріктірілген Hybrid (C) стратегиясы

**Таңдауы: біріктіру — бір тәсіл жеткіліксіз, әрқайсысынан ең жақсысын алу.**

```
TMNT Hybrid = DarkArshyn methodology (зерттеу) 
            + dekamaru runtime (Android) 
            + pop-bf-lab құралдары (BF lab) 
            + rePOP дисциплинасы (contingency)
```

| Қабат | Не аламыз | Қайдан | TMNT-да қалай |
|---|---|---|---|
| **Resource layer** | BIG bounded index, LZO envelope, DDS/MFT, OVA, 84-byte metadata contract, диагностика | DarkArshyn BIG.md + engine bootstrap + pop-bf-lab archives.py | `tools/tmnt_bf_inspect.py` BIG v37/BGEBF екі тармағы, келесі `Read-BIG` JSON/CSV дәл DarkArshyn contract-пен |
| **Runtime layer** | Kotlin Activity → JNI → C++17 libtmnt2007.so, Vulkan init, orientation fix, Mali custom driver, per-game settings, crash report | dekamaru experimental-android | Біздің `app/` фундаменті (minSdk29, arm64-v8a) дәл осы үлгімен кеңейеді — renderer/audio/input қосылады |
| **Tooling layer** | Python Tkinter BF browser, LZO decompress, mesh/texture swap | pop-bf-lab | TMNT BF-ны жергілікті қарау үшін optional Python helper (repo-ға міндет емес) |
| **Validation layer** | Smoke 80 frames, Vulkan validation zero errors, FPS panel, per-device logs | DarkArshyn + rePOP | `TESTING.md` бойынша Adreno/Mali бөлек FPS лог, synthetic GPU tests |
| **Contingency** | Static recompilation Xbox→ARM64 | rePOP | Тек егер Jade reimplementation тым күрделі болса, PE dump-тан кейін contingency ретінде қарау — қазір **емес** |

**Неге біріктіру?**
* DarkArshyn — қатесіз форматты түсінуге кепіл (жасанды filename ойлап таппау).
* dekamaru — қатесіз Android-ға жеткізуге кепіл (Mali қолдауы дәлелденді — сіздің “нормально істеген” тестіңізбен сәйкес).
* pop-bf-lab — жылдам итерация (Python GUI).
* rePOP — ең нашар сценарийде fallback, бірақ қазір басым емес.

**Не істемейміз:**
* Ешбір репоны fork етпейміз, код көшірмейміз (GPL/лицензиясыз risk).
* Wine/Winlator/emulator қолданбаймыз — барлығы native Vulkan + OpenAL/Oboe.
* Game data репоға салынбайды — SAF picker via `MainActivity.kt`.

## 5. Келесі қадамдар (біріктірілген жоспар)

1. **Stage 4 — Resource:** `tools/tmnt_bf_inspect.py` → `tools/read_bf_tmnt.py` (DarkArshyn Read-BIG contract: summary/header-hex/entries/diagnostics + SHA256, overlapping detection).
2. **Stage 5 — Renderer smoke:** `app/src/main/cpp/renderer` — textured quad (DarkArshyn engine bootstrap) + dekamaru Vulkan frame pacing (Android orientation/Mali).
3. **Stage 6 — Scene:** TMNT меню фонының 1-5 объекті (DarkArshyn 50 объект емес, кіші бастау).
4. **Stage 7 — Input/Audio:** dekamaru controller + OpenAL/Oboe.

---
*Бұл біріктірілген стратегия `ARCHITECTURE.md` ұсынысын нақтылайды: Hybrid C + PoP Android тәжірибесі (POP_ANDROID_REFERENCE) + DarkArshyn методологиясы (DARKARSHYN_STUDY).*
