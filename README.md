# Robocopy WCX

Плагин Total Commander 0.5. По Alt+F5 копирует выделенные файлы и каталоги через Microsoft Robocopy. Архив не создаёт.

Каталог назначения — путь из поля имени архива без расширения `.rbc`. Если Total Commander сам подставляет имя `pack`, плагин его отбрасывает. Перемещение исходных файлов не поддерживается.

`Robocopy.exe` берётся из Windows. Краткий итог дописывается в `%TEMP%\RobocopyWCX\robocopywcx.log`. Подробный список файлов по умолчанию выключен: его включает настройка «Подробный журнал в TEMP», и тогда рядом появляется `robocopy-*.log`.

## Установка

Откройте `RobocopyWCX-0.5.zip` из [Releases](https://github.com/chuikoff/RobocopyWCX/releases) в Total Commander. Он предложит поставить плагин с расширением `rbc`.

## Сборка

Нужны MSVC Build Tools 2022 для x86 и x64.

```
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
```

Скрипт собирает `out\x64\robocopy.wcx64`, `out\x86\robocopy.wcx` и установочный архив.
