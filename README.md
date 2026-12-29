# Robocopy WCX

[Русский](#русский) · [English](#english)

[![Release](https://img.shields.io/github/v/release/chuikoff/RobocopyWCX)](https://github.com/chuikoff/RobocopyWCX/releases)
[![License: MIT](https://img.shields.io/github/license/chuikoff/RobocopyWCX)](LICENSE)
[![Total Commander](https://img.shields.io/badge/Total%20Commander-WCX-green.svg)](https://www.ghisler.com/)
[![Windows](https://img.shields.io/badge/Windows-x86%20%7C%20x64-lightgrey.svg)](#)

Плагин-упаковщик Total Commander: по Alt+F5 копирует выделение через Microsoft Robocopy. Архив не создаёт.

---

## Русский

**Robocopy WCX** — плагин упаковщика (WCX) для [Total Commander](https://www.ghisler.com/). Alt+F5 копирует выделенные файлы и каталоги через Microsoft Robocopy. Архив не создаётся.

Каталог назначения — путь из поля имени архива без расширения `.rbc`. Если Total Commander сам подставляет имя `pack`, плагин его отбрасывает.

### Возможности

- Копирование выделенных файлов и каталогов через `Robocopy.exe`, который есть в Windows.
- Краткий итог каждой операции дописывается в `%TEMP%\RobocopyWCX\robocopywcx.log`. Число файлов в итоге — это состав копирования (существующие имена или обход каталога без точек соединения), а не строки журнала Robocopy. Результат операции — код выхода Robocopy. Прогресс по файлам идёт по журналу, в том числе для файлов внутри каталога, которых не было в списке Total Commander. Настройка «Хранить подробный журнал в TEMP» только оставляет этот список (`robocopy-*.log`); по умолчанию он удаляется.
- Точки соединения NTFS пропускаются.

### Требования

- Total Commander **32- или 64-бит** (в архиве `robocopy.wcx` и `robocopy.wcx64`).
- Windows с `Robocopy.exe`.

### Установка

1. Скачайте `RobocopyWCX-<версия>.zip` со страницы [Releases](https://github.com/chuikoff/RobocopyWCX/releases).
2. Откройте архив в Total Commander (Enter). Он подхватит `pluginst.inf` и предложит поставить плагин с расширением `rbc`.
3. После обновления полностью перезапустите Total Commander: он держит загруженную DLL до выхода.

### Использование

1. Выделите файлы и каталоги.
2. Нажмите Alt+F5 и в поле имени архива укажите путь назначения с расширением `.rbc` (расширение отбрасывается).
3. Итог операции смотрите в журнале `%TEMP%\RobocopyWCX\robocopywcx.log`.

### Настройки

В диалоге настроек плагина:

- профиль потоков (последовательный, сбалансированный, быстрый, максимальный, пользовательский) и число потоков 1–128. Подсказка из релиза 0.4: на локальном SSD быстрее всего были 8 потоков;
- переключатель `/J` (небуферизованный ввод-вывод) и `/Z` (возобновляемый режим);
- «Только содержимое» и флажок «Хранить подробный журнал в TEMP» (по умолчанию выключен, на прогресс не влияет);
- поведение при совпадении файлов: пропускать существующие, перезаписывать всё или как у Robocopy по умолчанию;
- число повторов и пауза между ними.

### Ограничения

- Архив не создаётся: плагин только копирует.
- Перемещение исходных файлов не поддерживается.

### Сборка

Нужны MSVC Build Tools 2022 для x86 и x64.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
```

Скрипт собирает `out\x64\robocopy.wcx64`, `out\x86\robocopy.wcx`, запускает тесты и пакует установочный архив. Техническое задание лежит в [docs/TZ_Robocopy_WCX_v1.2.md](docs/TZ_Robocopy_WCX_v1.2.md).

### Лицензия

MIT, текст в файле [LICENSE](LICENSE).

---

## English

**Robocopy WCX** is a Total Commander packer (WCX) plugin. Alt+F5 copies the selected files and folders with Microsoft Robocopy. It does not create an archive.

The destination folder is the path from the archive name field without the `.rbc` extension. If Total Commander fills in the name `pack` itself, the plugin drops it.

### Features

- Copies the selection with `Robocopy.exe` that ships with Windows.
- Each operation appends a short summary to `%TEMP%\RobocopyWCX\robocopywcx.log`. The file count is the copy set (existing names, or a directory walk that skips junction points), not lines from the Robocopy log. The operation result is the Robocopy exit code. Per-file progress follows the log, including files inside a selected folder that Total Commander did not list. "Keep the detailed log in TEMP" only retains that list (`robocopy-*.log`); by default it is deleted.
- NTFS junction points are skipped.

### Requirements

- **32- or 64-bit** Total Commander (the archive contains `robocopy.wcx` and `robocopy.wcx64`).
- Windows with `Robocopy.exe`.

### Install

1. Download `RobocopyWCX-<version>.zip` from [Releases](https://github.com/chuikoff/RobocopyWCX/releases).
2. Open the zip in Total Commander (Enter). It picks up `pluginst.inf` and offers to install the plugin with the `rbc` extension.
3. After an update, restart Total Commander completely: it keeps the loaded DLL until exit.

### Usage

1. Select files and folders.
2. Press Alt+F5 and enter the destination path with the `.rbc` extension in the archive name field (the extension is dropped).
3. Check the result in `%TEMP%\RobocopyWCX\robocopywcx.log`.

### Settings

In the plugin settings dialog:

- thread profile (sequential, balanced, fast, max, custom) and 1–128 threads. Hint from release 0.4: 8 threads were fastest on a local SSD;
- `/J` (unbuffered I/O) and `/Z` (restartable mode) switches;
- "data only" and "Keep the detailed log in TEMP" (off by default; progress does not depend on it);
- conflict handling: skip existing, overwrite all, or Robocopy default;
- retry count and wait between retries.

### Limitations

- No archive is created: the plugin only copies.
- Moving source files is not supported.

### Build

MSVC Build Tools 2022 for x86 and x64 are required.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
```

The script builds `out\x64\robocopy.wcx64` and `out\x86\robocopy.wcx`, runs the tests and packs the install archive. The technical specification is in [docs/TZ_Robocopy_WCX_v1.2.md](docs/TZ_Robocopy_WCX_v1.2.md) (Russian).

### License

MIT, see [LICENSE](LICENSE).

---

## Support / Поддержка

Если модуль помог — можно поддержать автора на Boosty.  
If this module helped you, you can support the author on Boosty:

**[Поддержать на Boosty / Support on Boosty](https://boosty.to/chuikoff)**
