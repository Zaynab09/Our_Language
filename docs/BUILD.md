# Сборка и тесты ZYRON

CMake собирает модули команды, CTest запускает их тесты. Нужны CMake 3.21 или новее и GCC или Clang с поддержкой C17. Компилятор MSVC не поддерживается: часть тестов использует возможности GCC и GNU ld.

## Установка в Windows

```powershell
winget install --id Kitware.CMake -e
winget install --id BrechtSanders.WinLibs.POSIX.UCRT -e
```

WinLibs содержит GCC и Ninja. После установки откройте новый терминал, чтобы обновился `PATH`, и проверьте `cmake --version`, `gcc --version`, `ninja --version`.

## Сборка и запуск тестов

Команды выполняются из корня проекта.

```sh
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

Для Release замените `debug` на `release`. Пресеты используют GCC и Ninja. Без Ninja, например в Linux с Make, подойдут обычные команды:

```sh
cmake -S . -B build/make -DCMAKE_BUILD_TYPE=Debug
cmake --build build/make --parallel
ctest --test-dir build/make --output-on-failure
```

### Полная проверка

Одна команда собирает проект в Debug и Release, запускает CTest и печатает итог по каждой конфигурации:

```sh
cmake -P cmake/check.cmake
```

Для общей сборки перед слиянием добавьте строгий режим: `cmake -DSTRICT=ON -P cmake/check.cmake`. Параметр `-DSANITIZE=ON` включает санитайзеры в Linux. Если что-то не собралось или тест не прошёл, команда завершается с ошибкой. В строгом режиме ошибкой считается и пропущенный или отключённый тест. Команда не останавливается на первой ошибке, а показывает результаты всех модулей. Отчёты JUnit лежат в `build/check-debug/test-results.xml` и `build/check-release/test-results.xml`.

На Linux и macOS в CTest входят `async.rescue_programs` и `async.cancellation`. Для ограничения времени [скриптам](../prototypes/async/rescue_e2e/README.md) нужен один из трёх инструментов — `timeout`, `gtimeout` или Perl. Обе проверки запускаются и на системах без GNU `--wrap`.

### Docker

Если Windows блокирует запуск тестов, выполните их в Docker. Команда для PowerShell из корня проекта:

```powershell
docker run --rm -v "${PWD}:/src:ro" debian:stable-slim sh -c "apt-get update && apt-get install -y gcc libc6-dev cmake ninja-build && cmake -DBUILD_ROOT=/tmp/build -P /src/cmake/check.cmake"
```

### Поиск гонок

ThreadSanitizer находит одновременный доступ к данным без блокировки. Он работает в Linux:

```sh
setarch -R cmake -DSANITIZE=thread -P cmake/check.cmake
```

`setarch -R` нужен, если тесты падают с `unexpected memory mapping`. В Docker для него добавьте параметр `--security-opt seccomp=unconfined`.

После обычной сборки один модуль можно проверить отдельно: `ctest --preset debug -R memory`.

| Параметр CMake | По умолчанию | Назначение |
| --- | --- | --- |
| `ZYRON_WERROR` | `ON` | Предупреждение компилятора останавливает сборку |
| `ZYRON_SANITIZE` | `OFF` | AddressSanitizer и UBSan. В MinGW не работает, нужен Linux |
| `ZYRON_SANITIZE_THREAD` | `OFF` | ThreadSanitizer. Не сочетается с `ZYRON_SANITIZE`, предупреждения не останавливают сборку |
| `ZYRON_REQUIRE_ALL` | `OFF` | Строгий режим: отсутствие обязательного модуля или пропуск его части останавливает настройку |
| `ZYRON_REQUIRED_MODULES` | Все 14 модулей | Список обязательных модулей |
| `BUILD_TESTING` | `ON` | Сборка тестов |

## Модули

Модуль подключается, если его файлы есть в текущей ветке. При настройке CMake печатает списки подключённых (`[x]`), отсутствующих (`[ ]`) модулей и пропущенных частей (`[-]`). После слияния новых файлов повторите `cmake --preset debug`.

| Модуль | Владелец | Тесты CTest | Что ещё нужно |
| --- | --- | --- | --- |
| `memory` | Ibrohim | `memory.unit`, `memory.audit` | — |
| `value` | Yahyo | `value.unit` | `memory`, `collections` |
| `ast` | Umedjon | `ast.standalone`, `ast.memory`, `ast.lexer` | `memory` и `lexer` для одноимённых тестов |
| `classes` | Umedjon | `classes.unit` | `memory` |
| `lexer` | Firuz | `lexer.literals`, `lexer.unit` | GNU ld `--wrap` для `lexer.unit` |
| `collections` | Firuz | `collections.unit` | — |
| `functions` | Behruz | `functions.symtable`, `functions.frame`, `functions.closure`, `functions.calls`, `functions.suspend`, `functions.unwind`, `functions.semantic` | Первым двум ничего; `functions.semantic` — `ast` и `value`; остальным — `value` |
| `iteration` | Zaynab | `iteration.unit`, `iteration.stream`, `iteration.generator`, `iteration.values` | `functions` и `value`; `iteration.values` — ещё `classes` |
| `parser` | Zaynab | `parser.syntax`, `parser.semantics`, `functions.parser` | `lexer` и `ast`; последним двум — ещё `functions` |
| `execution` | Yusuf | `execution.pipeline`, `execution.file`, `execution.validator`, `execution.metaclasses`, `execution.modules`, `execution.async`, `execution.async_oom`, `execution.cli`, `execution.programs` | `parser`, `functions`, `classes`, `value`, `async`, `metaclasses` |
| `async` | Shohrux | `async.unit` | — |
| `integration` | Ibrohim, Shohrux | `integration.async_frame`, `async.stress`, `async.vm`, `async.rescue_programs`, `async.cancellation`, `integration.runtime_roots`, `integration.generator_roots`, `integration.front_end`, `integration.collection_roots`, `integration.vm_roots` | Модули, которые соединяет тест |
| `metaclasses` | Ziyodullo | `metaclasses.*`, `async.fault` | `value`, `classes`, `functions`, `async` |
| `concurrency` | Nozim | `concurrency.sync`, `concurrency.isolation`, `concurrency.race_detected` | `memory` и `async` для `concurrency.isolation` |

У `metaclasses` свой `CMakeLists.txt`. Общая сборка подключает его и передаёт ему настоящие модули команды, поэтому вместе с тестами на заглушках запускаются и тесты с настоящими классами, кучей и планировщиком. Модуль `execution` использует общий декодер из `zy_lexer`. Тест `lexer.literals` работает и на macOS, где системный компоновщик не поддерживает GNU `--wrap`.

Тест `build.toolchain` проверяет, что код собирается как C17 и что `assert` в тестах работает и в Release.

## Как добавить свой модуль

1. Создайте `cmake/modules/<модуль>.cmake`:

   ```cmake
   zy_add_library(zy_example SOURCES src/example/example.c LINK zy_memory)

   if(BUILD_TESTING)
       zy_add_test(example.unit SOURCES tests/example/test_example.c LINK zy_example)
   endif()
   ```

2. В `CMakeLists.txt` добавьте `zy_add_module(example IF_EXISTS src/example/example.c)` после модулей, от которых он зависит, и имя модуля в `ZYRON_REQUIRED_MODULES`.
3. У каждого теста должна быть своя функция `main()`. Код возврата `0` означает успех.

Если зависимость ещё не попала в ветку, проверяйте её через `if(TARGET zy_memory)`, как в [functions.cmake](../cmake/modules/functions.cmake).

## Частые ошибки

- **`Process not started`, `BAD_COMMAND`** или **«Application Control policy has blocked this file»** в Windows — Smart App Control блокирует собранные программы без цифровой подписи. Сборка при этом проходит, но тесты не запускаются. Запустите их в Docker командой выше.
- **`CMake found 'MSVC'`** или **не найден компилятор** — установите WinLibs, откройте новый терминал и настройте сборку пресетом.
- **Сменился компилятор или генератор** — удалите каталог `build` и настройте проект заново.
