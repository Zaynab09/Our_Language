# Журнал разработки ZYRON v0.1

Команда разрабатывает язык ZYRON на C17. Целевой путь программы проходит от исходного файла .zy через лексер, парсер, анализатор и компилятор до байт-кода .zybc и стековой VM. Поведение языка определяет [спецификация](docs/LANGUAGE_SPEC.md).

В целевых программах и тестовых сценариях используйте `stop` для выхода из цикла, `use` для подключения модуля и `func` для объявления функции.

## Как вести журнал

Общий журнал собирается в develop. Каждый участник обновляет только свой раздел в своей ветке и включает запись в PR с кодом. Сохраняйте предыдущие записи. При конфликте объединяйте записи обеих сторон по [правилам разработки](CONTRIBUTING.md).

Для каждой работы добавьте строку с датой, шагом плана, статусом, командой тестирования и фактическим результатом. Свяжите запись с коммитом реализации и PR. После ревью автор переносит решение Zaynab и ссылку на её отзыв из PR. Статус «проверено» требует результатов тестов и подтверждения Team Lead.

**Участники:** [Yusuf](#yusuf), [Yahyo](#yahyo), [Ibrohim](#ibrohim), [Firuz](#firuz), [Zaynab](#zaynab), [Behruz](#behruz), [Umed](#umed), [Ziyodullo](#ziyodullo), [Nozim](#nozim), [Shohrux](#shohrux).

## Yusuf

**Ветка** `feature/execution`
**Обязанности** — Компилятор, байт-код, стековая VM и система модулей.

**План реализации**

1. Согласовать инструкции, операнды, эффект на стек и формат файла .zybc.
2. Реализовать генерацию кода для минимальной программы и её выполнение на VM.
3. Подключить загрузку модулей и диагностику ошибок загрузки.

**Критерии готовности** — Программа из README выводит 30; повреждённый байт-код отклоняется до исполнения; проверены загрузка модуля и ошибка отсутствующего модуля.

**Зависимости** — Umed — AST; Behruz — разрешённые имена и кадры; Yahyo — значения; Ziyodullo — диагностика.

**Статус шагов 1–3** — запланированы.

| Дата и выполненная работа | Статус | Тесты и результат | Коммит | PR | Решение Team Lead и ссылка на отзыв |
| --- | --- | --- | --- | --- | --- |
| Записей пока нет | План | Нет результатов | — | — | Ожидает сдачи |

## Yahyo

**Ветка** `feature/value-object`
**Обязанности** — Модель объектов и значений, типы данных и постепенная проверка типов.

**План реализации**

1. Описать представление Value, заголовок объекта, идентичность и равенство.
2. Реализовать операции над базовыми значениями и интерфейс проверки типов.
3. Согласовать статические проверки с анализатором и динамические проверки с VM.

**Критерии готовности** — Проверены равенство и идентичность, допустимое значение аннотированной переменной и отказ для несовместимого значения по согласованным правилам.

**Зависимости** — Ibrohim — владение памятью; Behruz — аннотации и анализ; Yusuf — проверки VM; Firuz — равенство ключей.

**Статус** — шаги 1 и 2 приняты и объединены с `develop` ([PR 7](https://github.com/Zaynab09/Our_Language/pull/7)). Шаг 3: функции проверки готовы, VM использует их через `CHECK_TYPE` (PR 6), к анализатору не подключены. Контракт: [VALUE_API.md](docs/VALUE_API.md).

**Ожидается** — Umed: PR с типами в AST; Zaynab: разбор аннотаций в парсере; Behruz: проверка аннотаций в анализаторе.

| Дата и выполненная работа | Статус | Тесты и результат | Коммит | PR | Решение Team Lead и ссылка на отзыв |
| --- | --- | --- | --- | --- | --- |
| 2026-12-24. Шаги 1–3: `ZyValue`, заголовок объекта, равенство, хеш, истинность, операции, `text`, проверка типов | В работе, для сборки нужен модуль памяти из PR 1 | GCC 16.2.1, Linux. `bash tests/value/run.sh release` и `undefined`: пройдены 4 из 4 групп. Разовая сверка 400 000 случайных операций с Python: 3 991 не сравнивалась (переполнение `real`), в 8 отличается только запись того же числа. С новым `value.h` проходят тесты Behruz (closure, functions, suspend), Shohrux (async_frame) и Ibrohim (runtime_roots, collection_roots). `sanitize` не запускался: в системе нет библиотеки ASan | [1cc67e3](https://github.com/Zaynab09/Our_Language/commit/1cc67e3) | — | Ожидает сдачи |
| 2026-12-24. Шаг 2: преобразования `whole(value)` и `real(value)` по правилам Zaynab, проверка диапазона | В работе, для сборки нужен модуль памяти из PR 1 | GCC 16.2.1, Linux. `bash tests/value/run.sh release` и `undefined`: пройдены 5 из 5 групп. Разовая сверка 150 000 строк с Python: расхождений нет. `sanitize` не запускался | [0b2c7e7](https://github.com/Zaynab09/Our_Language/commit/0b2c7e7) | — | Правила `whole` одобрены, ревью ожидается |
| 2026-12-24. Шаги 1–2: сравнение, хеш, истинность и вывод коллекций, новые сигнатуры `equal` и `hash` из `95e57bf` Firuz | В работе, для сборки нужны PR 1 и PR 4 | GCC 16.2.1, Linux. `bash tests/value/run.sh release` и `undefined`: пройдены 6 из 6 групп. Подсчёт выделений: 0 живых блоков при выходе. Проходят тесты Behruz (7266e88) и Shohrux (async_frame). `sanitize` не запускался | [f23717d](https://github.com/Zaynab09/Our_Language/commit/f23717d) | — | Ожидает сдачи |
| 2026-12-24. Шаг 2: уточнения Zaynab — `ValueError` для дробной степени отрицательного числа, таблица ошибок, тесты сдвигов, `octet` и хеша больших чисел | В работе, для сборки нужны PR 1 и PR 4 | GCC 16.2.1, Linux. `bash tests/value/run.sh release` и `undefined`: пройдены 6 из 6 групп. `sanitize` не запускался | [27f23f4](https://github.com/Zaynab09/Our_Language/commit/27f23f4) | — | Zaynab утвердила 18 предложений с уточнениями, они внесены. Ревью кода ожидается |
| 2026-12-24. Проверка памяти для всего модуля | Пройдена | `bash tests/value/run.sh sanitize` (ASan, UBSan, LeakSanitizer), GCC 16.2.1, Linux: 6 из 6 групп, ошибок и утечек нет | [27f23f4](https://github.com/Zaynab09/Our_Language/commit/27f23f4) | — | Ожидает ревью |
| 2026-12-24. Проверка совместимости с обновлёнными ветками команды | Пройдена | `bash tests/value/run.sh` в трёх режимах с памятью `5ffa8d0` и коллекциями `72bc3e9`: 6 из 6 групп. Коллекции Ibrohim вместе с Value под ASan и UBSan: без ошибок. Заголовки AST и классов Umed (`c54b8c0`) подключаются вместе с Value без конфликтов имён | — | — | Ожидает ревью |
| 2026-12-24. Шаг 1: виды `ZY_OBJ_CLASS` и `ZY_OBJ_METHOD`, для языка `callable` | В работе, для сборки нужны PR 1 и PR 4 | GCC 16.2.1, Linux. `bash tests/value/run.sh` в режимах `release`, `undefined`, `sanitize`: пройдены 6 из 6 групп. Тесты Behruz closure, functions, suspend проходят | [7130bef](https://github.com/Zaynab09/Our_Language/commit/7130bef) | — | Ожидает ревью |
| 2026-12-25. Исправления по ревью Zaynab: деление больших `whole` округляется один раз, `whole` в большой нечётной отрицательной степени сохраняет знак | На ревью | GCC 16.2.1, Linux. `bash tests/value/run.sh` в режимах `release`, `undefined`, `sanitize`: пройдены 6 из 6 групп, отдельно и вместе с `develop` (`ea818a4`). Новые тесты падают на прежнем коде. Разовая сверка с Python: 1 092 527 случайных делений и степеней, расхождений нет | [68d8c26](https://github.com/Zaynab09/Our_Language/commit/68d8c26) | — | Правила утверждены Zaynab 2026-12-25, финальное ревью ожидается |
| 2026-12-25. Влит `develop` (`ea818a4`), проверена работа с VM Yusuf (`d269643`) | На ревью | GCC 16.2.1, Linux. `bash tests/value/run.sh` в трёх режимах: 6 из 6 групп; `bash tests/memory/run.sh`: 17 из 17; `bash tests/run.sh` (лексер и коллекции): пройдены. `make test` и `make sanitize` из `feature/execution` с этой версией Value вместо `4e071a5`: пройдены, во временной копии | [ec684c5](https://github.com/Zaynab09/Our_Language/commit/ec684c5) | — | Финальное ревью ожидается |
| 2026-12-25. Шаги 1–3: модуль Value/Object объединён с `develop` | Принято | `bash tests/value/run.sh` в трёх режимах на `develop` (`f38d413`): 6 из 6 групп | [a025641](https://github.com/Zaynab09/Our_Language/commit/a025641) | [PR 7](https://github.com/Zaynab09/Our_Language/pull/7) | Zaynab приняла модуль 2026-12-25, ревью проведено после слияния. Отзыв получен сообщением |
| 2026-12-25. Шаг 3: проверка `CHECK_TYPE` в VM Yusuf (`af271c0`), номера `ZyType` закреплены тестом. Шаг 2: `\0` внутри коллекций печатается как `\0` | На ревью | GCC 16.2.1, Linux. `bash tests/value/run.sh` в режимах `release`, `undefined`, `sanitize`: 6 из 6 групп. `make test` и `make sanitize` в PR 6: пройдены | [21793eb](https://github.com/Zaynab09/Our_Language/commit/21793eb) | [PR 8](https://github.com/Zaynab09/Our_Language/pull/8) | Ожидает ревью |
| 2026-12-25. Проверка с обновлёнными ветками команды, документы приведены к текущему состоянию, код не менялся | На ревью | GCC 16.2.1, Linux. `bash tests/value/run.sh` в трёх режимах: 6 из 6 групп. Вместе с этой веткой под ASan и UBSan проходят тесты AST и классов Umed (`9416ed0`) и семь наборов Behruz (`a7410b3`). Наборы Ziyodullo (`ac8e182`): 19 из 19 и 13 из 13 | — | [PR 8](https://github.com/Zaynab09/Our_Language/pull/8) | Ожидает ревью |

## Ibrohim

**Ветка** `feature/memory-gc`
**Обязанности** — Аллокатор, арены, куча и сборщик мусора.

**План реализации**

1. Описать время жизни узлов AST и объектов исполнения.
2. Подготовить API арены, кучи и регистрации корней.
3. Подключить обход ссылок и проверить сохранение живых объектов при сборке.

**Критерии готовности** — Тесты покрывают освобождение арены, сохранение достижимого объекта, сбор недостижимого объекта и обработку отказа выделения памяти.

**Зависимости** — Yahyo — заголовок объекта; Umed — время жизни AST; Yusuf, Behruz и Zaynab — корни стека, кадров и генераторов.

**Статус шагов 1–3** — базовая реализация принята в `develop` через [PR #1](https://github.com/Zaynab09/Our_Language/pull/1). Новый набор тестов использует стековую VM из [PR #6](https://github.com/Zaynab09/Our_Language/pull/6) и общий парсер. [Инструкция и ограничения](docs/MEMORY.md#совместные-проверки).

| Дата и выполненная работа | Статус | Тесты и результат | Коммит | PR | Решение Team Lead и ссылка на отзыв |
| --- | --- | --- | --- | --- | --- |
| 2026-12-24 · Шаги 1–3. Аллокатор, арена AST, куча, корни и Mark-and-Sweep | Готово к ревью модуля | `bash tests/memory/run.sh` и `ASAN_OPTIONS=detect_leaks=0 bash tests/memory/run.sh sanitize` — по 12/12. `bash tests/memory/run.sh audit` — 122 598 выделений и столько же освобождений. LeakSanitizer не смог приостановить поток в среде проверки. | [b79113a](https://github.com/Zaynab09/Our_Language/commit/b79113ac29670dded3fa1c6cd9ee322aa2168512) | [#1](https://github.com/Zaynab09/Our_Language/pull/1) | [Влито в develop](https://github.com/Zaynab09/Our_Language/commit/7e6b462feb74da058c47aa511ad99905a0313b4f) |
| 2026-12-24 · Внешние ссылки C и проверка порога в безопасной точке | Реализовано в модуле, ожидает интеграции с VM | `bash tests/memory/run.sh`, `bash tests/memory/run.sh audit` и `ASAN_OPTIONS=detect_leaks=0 bash tests/memory/run.sh sanitize` — по 17/17. В аудите 122 620 выделений и 122 620 освобождений. GCC `-fanalyzer` без замечаний. | [09d0624](https://github.com/Zaynab09/Our_Language/commit/09d06241c68144594cafe748b50348d15fae73a7) | [#1](https://github.com/Zaynab09/Our_Language/pull/1) | [Влито в develop](https://github.com/Zaynab09/Our_Language/commit/7e6b462feb74da058c47aa511ad99905a0313b4f) |
| 2026-12-24 · Корни стека и задач, пять сценариев GC | Интеграция с прототипами, готово к ревью | `bash tests/memory/integration.sh` и `ASAN_OPTIONS=detect_leaks=0 bash tests/memory/integration.sh sanitize` — все 8 наборов прошли. Для пяти новых сценариев баланс живых блоков после завершения равен нулю. Модульные тесты — 17/17, аудит — 122 620 выделений и освобождений. | [30dd772](https://github.com/Zaynab09/Our_Language/commit/30dd7728a6e19d7419af8c55ca4da53c2148b117) | [#1](https://github.com/Zaynab09/Our_Language/pull/1) | [Влито в develop](https://github.com/Zaynab09/Our_Language/commit/7e6b462feb74da058c47aa511ad99905a0313b4f) |
| 2026-12-24 · Обход коллекций из [PR #4](https://github.com/Zaynab09/Our_Language/pull/4) и передача списка от задачи итератору | Прототип готов к ревью | `bash tests/memory/integration.sh` и `ASAN_OPTIONS=detect_leaks=0 bash tests/memory/integration.sh sanitize` — 10/10 наборов в обоих режимах. У всех 8 сценариев коллекций нулевой остаток блоков. Основные тесты — 17/17. | [d30caa1](https://github.com/Zaynab09/Our_Language/commit/d30caa167565f6d2507144f3e9f85f8c4d7944ea) | [#1](https://github.com/Zaynab09/Our_Language/pull/1) | [Влито в develop](https://github.com/Zaynab09/Our_Language/commit/7e6b462feb74da058c47aa511ad99905a0313b4f) |
| 2026-12-24 · Совместная сборка Memory, AST и [PR #2](https://github.com/Zaynab09/Our_Language/pull/2), проверка очистки после ошибок анализа | Зависимости проверены на прототипах. Для `seal` проверены лексер и таблица символов | `bash tests/memory/integration.sh release pr2` — AST и 33/33 тестов Behruz. `bash tests/memory/integration.sh` и `ASAN_OPTIONS=detect_leaks=0 bash tests/memory/integration.sh sanitize` — по 15/15 наборов. В шести программах проверен 131 отказ выделения, остаток блоков нулевой. Модульные тесты — 17/17, аудит — 122 620 выделений и освобождений. | [bf88b74](https://github.com/Zaynab09/Our_Language/commit/bf88b7487bf8db25ea905e0c9b6f4bd36603e7b9) | [#1](https://github.com/Zaynab09/Our_Language/pull/1) | [Влито в develop](https://github.com/Zaynab09/Our_Language/commit/7e6b462feb74da058c47aa511ad99905a0313b4f) |
| 2026-12-24 · Заголовок `ZyObject` для пяти коллекций, корни генераторов и адаптер ключей Value | Проверено на шести ветках команды | `bash tests/memory/integration.sh` и `ASAN_OPTIONS=detect_leaks=0 bash tests/memory/integration.sh sanitize` — 17/17 наборов в каждом режиме, в том числе 5 групп Value, 7 групп async с кадрами, 10 сценариев коллекций и 3 сценария генераторов. `bash tests/memory/integration.sh release pr2` — AST и 34/34 теста Behruz. `bash tests/memory/run.sh audit` — 17/17, 122 620 выделений и освобождений. GCC, Linux. | [93a6174](https://github.com/Zaynab09/Our_Language/commit/93a617477d6b401ffe2e2decaeb9d2420db95688) и [a7196c6](https://github.com/Zaynab09/Our_Language/commit/a7196c6d8fb7b6d6e90c691e96fe9412a7de3b9a) | [#1](https://github.com/Zaynab09/Our_Language/pull/1) | [Влито в develop](https://github.com/Zaynab09/Our_Language/commit/7e6b462feb74da058c47aa511ad99905a0313b4f) |
| 2026-12-24 · Общие `ZyCollection`, `zy_value_item_type()` и `ZySourceSpan`. Проверены циклы, вложенные ключи и позиция повторного объявления `seal x` | Проверено на шести ветках команды | `bash tests/memory/integration.sh` и `ASAN_OPTIONS=detect_leaks=0 bash tests/memory/integration.sh sanitize` — по 20/20 наборов. В 11 сценариях коллекций нулевой остаток блоков. `bash tests/memory/integration.sh release pr2` — AST и 47/47 тестов Behruz. `bash tests/memory/run.sh audit` — 17/17, выделено и освобождено 122 620 блоков. GCC, Linux. | [4348ac7](https://github.com/Zaynab09/Our_Language/commit/4348ac71663b6d786565b07ce3beb14cad1e2606) | [#1](https://github.com/Zaynab09/Our_Language/pull/1) | [Влито в develop](https://github.com/Zaynab09/Our_Language/commit/7e6b462feb74da058c47aa511ad99905a0313b4f) |
| 2026-12-24 · Обработчики ошибок после `await` и `emit`, создание списка с `zy_value_item_type()`, один поток для VM, кучи и Event Loop | Совместная сборка с [PR #5](https://github.com/Zaynab09/Our_Language/pull/5) проверена | `bash tests/memory/integration.sh cmake` и `ASAN_OPTIONS=detect_leaks=0 bash tests/memory/integration.sh cmake sanitize` — по 27/27 в Debug и Release, 11 обязательных модулей. `bash tests/memory/integration.sh` и режим `sanitize` — по 20/20 наборов, 12 сценариев коллекций. `bash tests/memory/run.sh audit` — 17/17, выделено и освобождено 122 620 блоков. GCC 14.2, CMake 3.31.10, Linux. | [299a10f](https://github.com/Zaynab09/Our_Language/commit/299a10f6283e271e0825932b8ad005a6dd4953d0) | [#1](https://github.com/Zaynab09/Our_Language/pull/1) | [Влито в develop](https://github.com/Zaynab09/Our_Language/commit/7e6b462feb74da058c47aa511ad99905a0313b4f) |
| 2026-12-25 · Корни стека VM и пула констант, отмена сборки, повторный запуск, парсер и управляемые итераторы | Локальная сборка 13 модулей, требуется ревью дополнения | `bash tests/memory/run.sh audit` — 17/17, 122 620 выделений и освобождений. `bash tests/memory/integration.sh` и `ASAN_OPTIONS=detect_leaks=0 bash tests/memory/integration.sh sanitize` — по 22/22 набора. Смоделировано 145 отказов при разборе и анализе и 10 в VM, остаток блоков нулевой. `bash tests/memory/integration.sh cmake` и `ASAN_OPTIONS=detect_leaks=0 bash tests/memory/integration.sh cmake sanitize` — по 38/38 в Debug и Release. Linux, GCC 14.2, временная конфигурация CMake 3.31.10. | [be324e5](https://github.com/Zaynab09/Our_Language/commit/be324e5dd54291156205bc16e81c01c592d53541) | Ожидает публикации | Ожидает ревью |

## Firuz

**Ветка** `feature/collections`
**Обязанности** — Коллекции list, tuple, map, set, vector, span и лексер.

**План реализации**

1. Согласовать Token, позиции в исходнике и правила отступов с парсером.
2. Реализовать токенизацию и диагностику ошибочных лексем.
3. Добавить представление и операции шести коллекций, включая доступ и перебор.

**Критерии готовности** — Проверены токены и позиции для корректного и ошибочного ввода; для каждой коллекции проверены согласованные операции, пустой случай и границы доступа, где применимо.

**Зависимости** — Zaynab — поток токенов и перебор; Yahyo — значения, равенство и хеширование; Ibrohim — хранение элементов.

**Статус шагов** — 1: Token API согласован с Zaynab 2026-12-24, общее имя `ZySourceSpan` принято Umed, AST из `c54b8c0` проверен вместе с Lexer; 2: на ревью; 3: контейнеры на C в работе, без подключения к Value, GC, Fault и VM.

**Ожидается** — Ziyodullo: переход диагностики на [ZySourceSpan](include/zyron/source_span.h); Zaynab, Yahyo, Ibrohim: перебор `span` через выходной параметр и ZyValue со статусами OK, DONE, ERROR; Yahyo: перевод `zy_value_item_equal` и `zy_value_item_hash` на статусы, глубина сравнения; Yahyo и Ibrohim: `ZyObject` первым полем GC-объекта коллекции; Ibrohim: подключение GC; Ziyodullo: Fault для неверного индекса и отсутствующего ключа.

**Решение от 2026-12-24** — Firuz подтвердил правила Yahyo: list, vector, map и set сравниваются по содержимому и не могут быть ключами; tuple может быть ключом, если все его элементы хешируются.

**Проверка** — `bash tests/run.sh all all` из корня репозитория.

| Дата и выполненная работа | Статус | Тесты и результат | Коммит | PR | Решение Team Lead и ссылка на отзыв |
| --- | --- | --- | --- | --- | --- |
| 2026-12-24. Шаги 1–2: Lexer — 30 ключевых слов, операторы, литералы, комментарии, INDENT/DEDENT, 9 видов ошибок в INVALID. Отличия от предложения Token API: поля `code` и `error`, раздельные WHOLE и REAL, имя `ZySourceSpan`. Escape-последовательности и UTF-8 внутри text не проверяются | На ревью | `bash tests/run.sh lexer all` — `gcc:14` в Docker (Linux), флаги `-std=c17 -pedantic-errors -Wall -Wextra -Werror -Wconversion -Wshadow`; release и ASan/UBSan: PASS. Через CTest не проверялось | `daf6ebc` | [PR 4](https://github.com/Zaynab09/Our_Language/pull/4) | Ожидает согласования API |
| 2026-12-24. Шаг 3: list, tuple, vector, map, set, span — динамический массив, хеш-таблица с открытой адресацией и порядком вставки, индексы с нуля, курсоры перебора. Элементы копируются по байтам, ошибки возвращаются кодом. Value, GC, Fault, срезы и VM не подключены | В работе | `bash tests/run.sh collections all` — `gcc:14` в Docker (Linux), флаги `-std=c17 -pedantic-errors -Wall -Wextra -Werror -Wconversion -Wshadow`; release и ASan/UBSan: PASS. Через CTest не проверялось | `c740393` | [PR 4](https://github.com/Zaynab09/Our_Language/pull/4) | Ожидает ревью |
| 2026-12-24. Шаг 1: `ZySourceSpan` вынесен в общий заголовок `include/zyron/source_span.h` по предложению Zaynab; в контракте Lexer записано, что поток всегда заканчивается EOF | На ревью | `bash tests/run.sh all all` — `gcc:14` в Docker (Linux); release и ASan/UBSan: PASS. Через CTest не проверялось | `349f760` | [PR 4](https://github.com/Zaynab09/Our_Language/pull/4) | Предложено Zaynab в переписке; PR ожидает ревью |
| 2026-12-24. Тесты: проверка утечек не учитывает блоки, выделенные системой до `main` (сбой на Windows нашёл Behruz). Код Lexer и коллекций не менялся | На ревью | `bash tests/run.sh all all` — `gcc:14` в Docker (Linux); release и ASan/UBSan: PASS. Случай Windows смоделирован в Linux: с 2 блоками до `main` старые тесты падают, новые проходят. Windows, GCC 16.2.0, `b441c4d`: Behruz сообщил, что `bash tests/run.sh all release` — PASS, а намеренно добавленную утечку тесты находят; sanitize на Windows не запускался | `40166dd` | [PR 4](https://github.com/Zaynab09/Our_Language/pull/4) | Ожидает ревью |
| 2026-12-24. Шаг 3, по запросу Yahyo: `equal` и `hash` возвращают статус, пишут результат через указатель и получают `context` (например, для ограничения глубины); добавлен `ZY_COLL_ERROR`; сравнение содержимого для list, vector, map, set. Несовместимо с прежним `ZyItemType` | На ревью | `bash tests/run.sh all all` — `gcc:14` в Docker (Linux); release и ASan/UBSan: PASS. Отдельно проверено с `ZyValue` из `e19a3e0` через временный адаптер: ключи 1 и 1.0, true, text, NaN, сравнение map. Windows, GCC 16.2.0, `62c858d`: Behruz сообщил, что `bash tests/run.sh all release` — PASS | `95e57bf` | [PR 4](https://github.com/Zaynab09/Our_Language/pull/4) | Ожидает ревью |

## Zaynab

**Ветка** `feature/iteration`
**Обязанности** — Парсер, протокол iterable, итераторы, генераторы, cycle, iter(), next() и emit. Как Team Lead координирует контракты и интеграцию.

**План реализации**

1. Согласовать грамматику и преобразование токенов в AST.
2. Реализовать протокол перебора, iter(), next() и выполнение cycle.
3. Добавить приостановку на emit и возобновление генератора с сохранением кадра.

**Критерии готовности** — Парсер строит ожидаемый AST и локализует синтаксическую ошибку; тесты различают элемент, конец и ошибку итерации и подтверждают продолжение генератора после emit.

**Зависимости** — Firuz — токены и коллекции; Umed — узлы AST; Behruz — кадры; Yusuf — инструкции VM; Ibrohim — корни приостановленного кадра.

**Шаг 1** — [Pratt Parser и Recursive Descent Parser](prototypes/parser/descent.h) принимают исходный текст через Lexer Firuz и строят модуль через AST API Umed. Первый сбой возвращает диагностику с общим байтовым диапазоном. Исходник и арена принадлежат вызывающему коду.

**Шаг 2** — [Iterator Protocol](include/zyron/iterator.h) перенесён в C Runtime. Курсор выдаёт `ZyValue` через выходной параметр и удерживает источник через GC. Сквозные тесты с Collections `72bc3e9` прошли для list, tuple, vector, span, map и set.

**Шаг 3** — реализован [изолированный C17-прототип генератора](prototypes/iteration/generator.h). Кадр хранит локальные данные и точку продолжения между выдачами. Для интеграции с языком ещё нужны кадры вызова, инструкции VM и правила GC.

| Дата и выполненная работа | Статус | Тесты и результат | Коммит | PR | Решение Team Lead и ссылка на отзыв |
| --- | --- | --- | --- | --- | --- |
| 2026-12-24 · Foundation, план Parser и Iterator Protocol | Прототип протестирован отдельно, общая сборка отсутствует | `cc -std=c17 -pedantic-errors -Wall -Wextra -Werror prototypes/iteration/iterator.c prototypes/iteration/test_iterator.c -o /tmp/zyron-iterator && /tmp/zyron-iterator` — код 0. Проверены независимые курсоры, OK с NULL, DONE, ERROR и повторный вызов после завершения. ASan и UBSan — код 0 с `ASAN_OPTIONS=detect_leaks=0`. | [4cae24c](https://github.com/Zaynab09/Our_Language/commit/4cae24ce5c58be8668ae0d8d9a89330a4fb7dfe2) | — | Ожидает ревью |
| 2026-12-24 · Review Iterator Protocol и предложения API | Исправлена проверка состояния курсора и callback. Для Firuz и Umed подготовлены отдельные [Token API](docs/TOKEN_API_PROPOSAL.md) и [AST API](docs/AST_API_PROPOSAL.md). Ожидается согласование. | Полный C17-тест из предыдущей записи прошёл с `-fanalyzer` и отдельно с `-fsanitize=address,undefined -fno-sanitize-recover=all` и `ASAN_OPTIONS=detect_leaks=0`. Проверены конечные состояния и граница SIZE_MAX. Сборка тестов с `-DNDEBUG` отклонена как ожидалось. | [2e3e229](https://github.com/Zaynab09/Our_Language/commit/2e3e229dee15a192e76bd2c4b82a5246c2491d76) | — | Ожидает ревью |
| 2026-12-24 · Generator Prototype | Реализованы CREATED, RUNNING, SUSPENDED, CLOSED и выдача через `return zy_generator_emit(item)`. Переиспользуется результат Iterator Protocol. | Тесты генератора и итератора прошли в четырёх сборках GCC. Проверены ленивый старт, повторный вход, две точки выдачи, независимые кадры, пустое значение, DONE и ERROR до и после выдачи. | См. историю этого раздела | — | Ожидает ревью |
| 2026-12-24 · Pratt Parser Prototype | Prefix и infix, Binding Power по §6.9, скобки, ассоциативность и ошибки с индексом токена. Цепочки сравнений без скобок отложены до решения команды. | 12 положительных проверок полных деревьев и 11 проверок ошибок и ограничений. Pratt Parser, Iterator и Generator прошли строгий C17, GCC -fanalyzer, ASan и UBSan. Все 12 прогонов вернули 0. | См. историю этого раздела | — | Ожидает ревью |
| 2026-12-24 · Recursive Descent Parser | [Изолированный прототип](prototypes/parser/descent.c) строит программу, блоки и инструкции. Выражения делегируются Pratt Parser. Token API и AST API ожидают согласования. | Проверены дерево вложенной программы, пустая программа, 15 ошибочных входов и регрессии Pratt, Iterator, Generator. Все 16 прогонов в строгом C17, с GCC -fanalyzer, ASan и UBSan завершились с кодом 0. | См. историю раздела | — | Ожидает ревью |
| 2026-12-24 · Проверка зависимостей Parser | Интеграция заблокирована. Доступные копии веток Firuz и Umed указывают на `be38972` и содержат только документацию. Нужны согласованный Token API и поток токенов Lexer от Firuz, а также согласованный AST API построения узлов от Umed. | Git fetch и GitHub API недоступны, актуальные удалённые версии не подтверждены. Сквозной разбор `x = 10 + 20` и `show(x)` отложен до подтверждения зависимостей. | См. историю раздела | — | Ожидает владельцев API |
| 2026-12-24 · Интеграция Parser, Lexer и AST | Локальные версии Firuz `e6d25ed` и Umed `c54b8c0`. Проверены присваивания, seal, вызовы, функции, циклы, ветвления, blueprint и операторы. | `prototypes/parser/run_tests.sh` — строгий C17, затем ASan + UBSan с обнаружением утечек. Оба прогона вернули 0. Проверены дерево для `x = 10 + 20` и `show(x)`, вложенные блоки, byte spans, диагностика и отказ каждого выделения AST во вложенном примере. | См. историю раздела | — | Ожидает ревью |
| 2026-12-24 · Runtime Iterator Protocol | Добавлены iter/next для list, tuple, vector, map (ключи), set и ленивого span. Независимые GC-объекты итераторов трассируют источник до DONE или ERROR. | Строгий C17 и ASan/UBSan с обнаружением утечек прошли для ядра на list, tuple, vector, span и регрессии генератора. Проверены nil, пустой ввод, изменение list, повторный DONE/ERROR и освобождение источника после GC. Сквозной тест шести типов с адаптером Memory и классом Umed добавлен. Его сборка блокируется в `zy_value_item_type()`: Firuz `e6d25ed` предоставляет bool-callback, Yahyo `93a8bc3` ожидает ZyCollStatus и context; также отсутствует ZY_COLL_ERROR. Ibrohim `ab78838` проверял Collections `72bc3e9`, этот объект отсутствует локально. | См. историю раздела | — | Ожидает совместимой версии Collections |
| 2026-12-24 · Сквозная проверка Iterator Runtime | Подтверждена совместимость Collections `72bc3e9`, Value `93a8bc3`, Memory `ab78838` и Classes `c54b8c0`. Блокер сборки закрыт. | `prototypes/iteration/run_tests.sh full` прошёл в строгом C17 и под ASan + UBSan с `ASAN_OPTIONS=detect_leaks=1`. Проверены шесть типов, порядок ключей map и элементов set, nil, пустые коллекции, независимые курсоры и сохранение объектов при GC. Замена значения map и повторное добавление в set сохраняют курсор. После удаления ключа или элемента курсор возвращает ERROR, а GC освобождает источник. | См. историю раздела | — | Ожидает ревью |
| 2026-12-25 · Generator Runtime и Suspend/Resume | Объект stream использует кадры Behruz из `93ada06`. Первый next запускает тело, emit сохраняет кадр, iter возвращает тот же stream. Исполнение тела проверено тестовым callback. Подключение интерпретатора предстоит. | `prototypes/iteration/run_tests.sh full` прошёл в строгом C17 и отдельно с `-fsanitize=address` (detect_leaks=1), `-fsanitize=undefined -fno-sanitize-recover=all` и `-fsanitize=leak`. Для ASan и LSan использован `-no-pie`, проверка утечек выполнена вне ptrace. Проверены повторный вход, IP, локальные и временные значения через GC, новый base, DONE/ERROR, нехватка памяти и пределы стеков. | См. историю раздела | — | Ожидает ревью |
| 2026-12-25 · Повторное ревью Parser и Iterator | Семь арифметических составных присваиваний простому имени строят ASSIGN с BINARY (§6.4). Parser передаёт параметры в AST, первый `this` у метода проверяет Semantic. | В свежем одно-веточном клоне прошли Pratt, Recursive Descent, Parser + Semantic, курсоры шести коллекций, генератор и stream с GC. | Рабочая копия | — | Ожидает ревью |
| 2026-12-25 · Parser: AST 9416ed0 и Attempt/Rescue/Ensure | Добавлены list literals, compound assignment для NAME/INDEX/MEMBER с однократным target в AST, `meta=Name` в blueprint при одиночном наследовании, Attempt/Rescue/Ensure и Trigger. Устаревшие тесты двух баз и отказа от сложных compound targets исправлены по AST и §12.1; строгие проверки сохранены. | `bash prototypes/parser/run_tests.sh` прошёл Debug и Release (`-O2 -UNDEBUG`); ASan+UBSan прошёл с `ASAN_OPTIONS=detect_leaks=0` (LeakSanitizer в этом окружении недоступен из-за ptrace). `bash prototypes/iteration/run_tests.sh full` прошёл: Iterator, Generator, stream и GC roots. | Рабочая копия | — | Ожидает ревью |
| 2026-12-25 · Async/await в Parser | AST Умеда `419270b`. Для `async func` Parser выставляет `is_async`, для обычного `func` флаг остаётся ложным. В `await f() + x` левый операнд суммы — UNARY над CALL. | Parser и Parser/Semantic прошли Debug, Release с активными assert и ASan/UBSan. Проверены диапазоны узлов, ошибки после `async` и `await` и поиск имени в операнде. Полный набор Iterator/Generator прошёл Debug, Release и ASan/UBSan. После очистки тестовой арены в негативных случаях blueprint оба набора прошли с detect_leaks=1 вне ptrace. | См. историю раздела | — | Ожидает ревью |
| 2026-12-26 · Финальная проверка PR №12 с develop `45ff133` и аннотациями PR №13 | Обновление прошло без конфликтов. | `bash prototypes/parser/run_tests.sh`, `bash prototypes/iteration/run_tests.sh full` и `make test` в Compiler/VM `ef50a07` с Parser/Runtime из этого коммита, AST `419270b`, Semantic `15cdcd5` и Async `bfa3b23` прошли в Debug, Release и ASan/UBSan/LeakSanitizer (`detect_leaks=1`). В каждом режиме прошли 22 теста Semantic, 5 Parser + Semantic и 32 программы через run и exec. | `b08a6bb` | [№12](https://github.com/Zaynab09/Our_Language/pull/12) | Ожидает слияния |

Из корня клона выполните `bash prototypes/parser/run_tests.sh` и `bash prototypes/iteration/run_tests.sh full`. Для проверки ядра итератора используйте режим `core`. Скрипты извлекают опубликованные SHA из `prototypes/test_dependencies.sh` во временный каталог. В неполном клоне недостающие объекты загружаются из `origin`. Lexer, Collections и Memory взяты из принятого develop `ea818a4`, AST и Classes — `419270b`, Value — `a025641`, Semantic и Frames — `987f75c`.

AST Умеда `419270b` сохраняет list literal, `assign.compound_op`, `blueprint.meta` и Attempt/Rescue/Ensure. Локальная Semantic-зависимость `987f75c` принимает эти узлы; Parser сохраняет составную цель целиком, чтобы Runtime мог вычислить её один раз. Остальные участники для этой Parser-интеграции не блокируют.

## Behruz

**Ветка** `feature/functions-closures`
**Обязанности** — Функции, кадры вызова, области видимости, таблица символов, замыкания, декораторы и семантический анализ.

**План реализации**

1. Описать привязки имён и проверки узлов AST.
2. Реализовать вызов и возврат с кадрами и локальными слотами.
3. Добавить захват переменных и применение декораторов по согласованной семантике.

**Критерии готовности** — Проверены вложенный вызов, захваченное значение после возврата, вызов декорированной функции и диагностика неизвестного имени.

**Зависимости** — Umed — AST; Yahyo — типы; Yusuf — VM; Ibrohim — время жизни захваченных значений.

**Статус шага 1** — код готов, на ревью: таблица символов и проверки всех видов узлов текущего AST (419270b); анализатор проверен с настоящим Parser.
**Статус шагов 2–3** — код готов, на ревью: кадры вызовов, замыкания, приостановка и обработчики ошибок; декоратор как функция-обёртка проверен на тестовой VM. Все четыре критерия готовности проверены тестами. В VM из PR 6 (ef50a07) подключены вызовы, замыкания, приостановка и обработчики ошибок.
**Ожидается** — Umed: PR с AST (`feature/classes`, 419270b); Zaynab: повторное ревью PR 2 и решение по имени `cancel`.

| Дата и выполненная работа | Статус | Тесты и результат | Коммит | PR | Решение Team Lead и ссылка на отзыв |
| --- | --- | --- | --- | --- | --- |
| 2026-12-24. Шаг 1: таблица символов — слоты, вложенные scope, `seal`, пометка захваченных переменных. Типы, встроенные имена и диагностика не реализованы. На согласование: `x = 5` во вложенной функции создаёт локальную переменную; `seal` для уже объявленного имени — ошибка | На ревью | `gcc -std=c17 -Wall -Wextra -Wpedantic -Werror -g -Iinclude src/compiler/symtable.c tests/test_symtable.c -o test_symtable` — GCC 16.2.0, Windows, без предупреждений; пройдено 5 из 5 тестов. В Linux и через CTest не проверялось | `70fb2ab` | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | Ожидает ревью |
| 2026-12-24. Шаг 1: правила scope и `seal` внесены в спецификацию (4.3, 8.2), добавлены тесты | На ревью | Та же команда сборки, GCC 16.2.0, Windows; пройдено 7 из 7 тестов | `ec8c2a7` | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | Правила предложены Zaynab в переписке; PR ожидает ревью |
| 2026-12-24. Шаг 2: кадры вызовов — слоты аргументов, вложенные вызовы, рекурсия, ошибки числа аргументов и глубины (1000). Соглашение о вызовах ещё не согласовано с Yusuf | В работе | `gcc -std=c17 -Wall -Wextra -Wpedantic -Werror -g -Iinclude src/vm/frame.c tests/test_frame.c -o test_frame` — GCC 16.2.0, Windows; пройдено 4 из 4 тестов на тестовой мини-VM. В Linux и в настоящей VM не проверялось | `2e811d1` | — | — |
| 2026-12-24. Шаг 3: список захваченных переменных для замыканий, включая передачу через промежуточную функцию | В работе | `gcc -std=c17 -Wall -Wextra -Wpedantic -Werror -g -Iinclude src/compiler/symtable.c tests/test_symtable.c -o test_symtable` — GCC 16.2.0, Windows; пройдено 7 из 7 тестов. В Linux не проверялось | `c2a86aa` | — | — |
| 2026-12-24. Шаг 3: cell-объекты и замыкания на куче Ibrohim. `include/zyron/value.h` — временная замена до Value API Yahyo | В работе, для сборки нужен модуль памяти из PR 1 | GCC 16.2.0, Windows, `-std=c17 -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow` вместе с `src/memory/*.c` из `feature/memory-gc` (f856e5b); пройдено 5 из 5 тестов `tests/test_closure.c`. В Linux и в настоящей VM не проверялось | `26da994` | — | — |
| 2026-12-24. Шаги 2–3: совместная проверка вызовов, замыканий и декоратора-обёртки из спецификации 8.3 | В работе, для сборки нужен модуль памяти из PR 1 | GCC 16.2.0, Windows, те же флаги, что для замыканий; пройдено 6 из 6 тестов `tests/test_functions.c` на тестовой VM со сборкой мусора перед каждой инструкцией. В Linux и в настоящей VM не проверялось | `24b2083` | — | — |
| 2026-12-24. Шаг 2: приостановка и возобновление кадра для `emit` и `await`, [описание интерфейса](docs/FUNCTIONS_API.md). Способ хранения согласован с Shohrux. Обработчики ошибок не сохраняются | В работе, для сборки нужен модуль памяти из PR 1 | GCC 16.2.0, Windows, те же флаги; пройдено 3 из 3 тестов `tests/test_suspend.c`. Отдельно вне репозитория проверены две корутины на цикле событий из `feature/async`. В Linux и в настоящей VM не проверялось | `21ccda4` | — | — |
| 2026-12-24. Шаг 1: семантический анализатор на AST Umed — имена, параметры, замыкания, генераторы, место `give`, `emit`, `stop`, `skip`. Останавливается на первой ошибке, типы не проверяет | В работе, для сборки нужны AST из `feature/classes` (e2d406b) и модуль памяти из PR 1 | GCC 16.2.0, Windows, те же флаги и `-DZY_AST_WITH_MEMORY`; пройдено 5 из 5 тестов `tests/test_semantic.c`. Отдельно вне репозитория проверены отказы выделения памяти и отсутствие утечек. С настоящим Parser и в Linux не проверялось | `5540110` | — | — |
| 2026-12-24. Шаг 1: `give` внутри генератора запрещён; правила о `seal`, неизвестных именах и повторе параметров внесены в спецификацию (4.3, 8.2, 10.3) | На ревью | GCC 16.2.0, Windows, та же команда; пройдено 6 из 6 тестов `tests/test_semantic.c`, всего 33 из 33. `seal` проверен в таблице символов: узла AST пока нет | `fbcf829` | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | Правила v0.1 согласованы с Zaynab в чате команды; ревью PR после принятия Memory API и AST API |
| 2026-12-24. Шаг 3: временный `value.h` заменён файлом Yahyo из `feature/value-object` (e19a3e0), `ZyCell` и `ZyClosure` получили заголовок `ZyObject` | В работе, для сборки нужны AST из `feature/classes` и модуль памяти из PR 1 | GCC 16.2.0, Windows, `-std=c17 -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow`, отладочная и `-O2 -DNDEBUG`, вместе с модулем Yahyo; пройдено 34 из 34 тестов. Новый тест вида объекта падал до изменения. В Linux и в настоящей VM не проверялось | `ac41737` | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | — |
| 2026-12-24. Шаг 2: обработчики ошибок — таблица в `ZyFunction`, закрытие кадров до ближайшего `rescue` или `ensure`, работа после приостановки, [описание интерфейса](docs/FUNCTIONS_API.md). Четыре правила `ensure` предложены команде, но не согласованы. Без узлов AST, Fault и настоящей VM | В работе, для сборки нужны AST из `feature/classes` и модуль памяти из PR 1 | GCC 16.2.0, Windows, `-std=c17 -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow`, отладочная и `-O2 -DNDEBUG`; пройдено 8 из 8 тестов `tests/test_unwind.c`, всего 42 из 42. Тесты обнаружили все 7 намеренно внесённых ошибок. `ZyFunction` получил два поля: тестам `feature/async` и `feature/memory-gc` при обновлении нужно изменить по одной строке, с этой правкой они проходят. В Linux не проверялось | `b6b5729` | — | — |
| 2026-12-24. Шаг 3: копия `value.h` удалена, чтобы не было конфликтов с `feature/value-object` | В работе, для сборки нужны AST из `feature/classes`, модуль памяти из PR 1 и Value из `feature/value-object` | GCC 16.2.0, Windows, те же флаги, отладочная и `-O2 -DNDEBUG`, с Value 6367f17; пройдено 42 из 42 тестов. В Linux не проверялось | `a7e4239` | — | — |
| 2026-12-24. Шаг 1: анализатор обрабатывает `when`/`maybe`/`else`, `until`, `null`, `seal`, индексы, атрибуты и `blueprint`; переход на `ZySourceSpan`. Поля класса не поддерживаются | В работе, для сборки нужны AST из `feature/classes` (c54b8c0) и модуль памяти из PR 1 | GCC 16.2.0, Windows, `-std=c17 -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow -DZY_AST_WITH_MEMORY`, отладочная и `-O2 -DNDEBUG`; пройдено 11 из 11 тестов `tests/test_semantic.c`, всего 47 из 47. Тесты обнаружили все 17 намеренно внесённых ошибок. Отдельно пройден тест Ibrohim со 131 отказом памяти, для Windows в него добавлен вызов `zy_test_start()`. В Linux не проверялось | `bf2be88` | — | — |
| 2026-12-24. Шаги 1–3: дополнительная проверка всей ветки без изменения кода | На ревью | GCC 16.2.0, Windows, `-fsanitize=undefined -fsanitize-trap=undefined`: пройдено 47 из 47 тестов; `-fanalyzer`: замечаний нет. Анализатор на программе с новыми узлами: 29 отказов памяти, утечек нет (тест вне репозитория). Общая сборка CMake из `feature/concurrency` (745fe8d), Debug и Release: прошли все 7 тестовых программ ветки. С настоящими Parser и VM не проверялось | `9b83659` | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | Ожидает ревью |
| 2026-12-25. Исправления по ревью Zaynab: защита от переполнения при росте массивов таблицы символов, захватов и функций; обязательный первый параметр `this` у методов; одинаковый результат для пустого исходника `("", 0)` и `(NULL, 0)` | На ревью | GCC 16.2.0, Windows: пройдено 49 из 49 тестов в Debug, Release и с `-fsanitize=undefined -fsanitize-trap=undefined`; `-fanalyzer` для `semantic.c` и `symtable.c`: замечаний нет. Новые тесты падают на прежнем поведении. Рост массива до предела проверен через расчёт ёмкости, настоящие массивы такого размера не создавались. В Linux эта версия не проверялась | `c05805e` | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | Ожидает повторного ревью |
| 2026-12-25. Анализатор проверен с настоящими Lexer и Parser, код анализатора не менялся | На ревью | `tests/integration/test_parser_semantic.c`: 4 теста, GCC 16.2.0, Windows, Debug с UBSan и Release; Parser ee579d6, Lexer 72bc3e9, AST c54b8c0, память 75c9008. Из 37 примеров спецификации 20 проходят анализ; в примере 10.2 анализатор верно сообщает о неизвестном имени `numbers`, оно в отрывке не объявлено; 16 Parser пока не принимает: литералы коллекций, аннотации типов, `+=`, `?.`, `attempt`, `async`. Общая сборка CMake (a516b59), Debug и Release: прошли все 7 тестовых программ ветки, новый тест в неё не входит | `b18a725` | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | Ожидает повторного ревью |
| 2026-12-25. Исправления по повторному ревью Zaynab: проверка начальной ёмкости в `zy_next_capacity`, размеров замыкания и приостановленного кадра. Правила `ensure` утверждены Zaynab и внесены в спецификацию (12.1) | На ревью | GCC 16.2.0, Windows: пройдено 50 из 50 тестов в Debug, Release и с UBSan, 4 из 4 с настоящим Parser. Новые тесты падают на прежнем коде. `-fanalyzer` выдаёт одно предупреждение об утечке в `add_capture`; оно ложное: счётчик выделений на 1000 захватах показал, что вся память освобождена. В Linux эта версия не проверялась | `02d157c` | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | Ожидает повторного ревью |
| 2026-12-25. Исправление по замечанию Zaynab: `zy_next_capacity` при `item_size == 0` возвращает 0 и не делит на ноль | На ревью | GCC 16.2.0, Windows: пройдено 50 из 50 тестов в Debug, Release и с UBSan, 4 из 4 с настоящими Lexer (030e36f) и Parser (ee579d6). На прежнем коде новая проверка в тесте падает, UBSan находит деление на ноль. В Linux эта версия не проверялась | `ed2e61f` | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | Ожидает финальной проверки Zaynab |
| 2026-12-25. PR 2 одобрен Zaynab. Анализатор, кадры и вызовы функций проверены в VM Yusuf из PR 6 (6ff7f71), код этой ветки не менялся | Одобрено, слияние после AST Umed | GCC 16.2.0, Windows, UBSan: тесты `test_execution`, `test_file` и `test_validator` пройдены; функции и рекурсия в программах `.zy` работают. CLI собран с временной заменой `realpath` и `lstat`, `test_cli.sh` не запускался. 50 из 50 тестов этой ветки проходят в Debug с Value a025641. Захват переменных и `emit` VM пока не поддерживает. В Linux не проверялось | `23e3e1a` | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2), [PR 6](https://github.com/Zaynab09/Our_Language/pull/6) | Подключить замыкания и `emit` к VM по согласованию с Yusuf |
| 2026-12-25. Объект Fault из `feature/metaclasses` (c6c5b16) проверен с кадрами, обработчиками и приостановкой, код этой ветки не менялся | Ждём узлы AST от Umed | GCC 16.2.0, Windows. Тесты Ziyodullo: 10 из 10. Отдельная программа вне репозитория с Value и памятью из `develop` (f38d413), Debug с UBSan и `-O2 -DNDEBUG`, сборка мусора перед каждой инструкцией: перехват ошибки из вызванной функции, повторный `trigger` после `ensure` с паузой, замена ошибки в `ensure`, неперехваченная ошибка. Без корней GC программа падает. С настоящей VM и в Linux не проверялось | `69b3a2e` | — | Узлы `attempt`, `rescue`, `ensure`, `trigger`: Umed |
| 2026-12-25. Анализатор проверяет литералы списков: узел `ZY_AST_LIST` из `feature/classes` (de28948), по запросу Umed. Аннотации типов пока не проверяются | На ревью | GCC 16.2.0, Windows: пройден 51 из 51 теста в Debug с UBSan и Release, 4 из 4 с настоящим Parser (ffaf3c5). Без изменения сборка с новым AST падает на `-Werror=switch`, новый тест тоже падает. Общая сборка CMake (a516b59) с ветками Umed и `develop`: 15 из 16 тестов в Debug и Release. Не проходит `memory.audit`, он так же падает на Windows на `develop` без этой ветки. Parser литералы списков ещё не принимает. В Linux не проверялось | `18d9cb3` | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | Сливать после AST Umed |
| 2026-12-25. Анализатор проверяет `attempt`, `rescue`, `ensure` и `trigger` на узлах Umed (`feature/classes`, 90a48c9). `give`, `stop` и `skip` не могут выйти из `ensure`: новая ошибка `ZY_SEMANTIC_LEAVES_ENSURE` | На ревью. Parser и VM эти инструкции ещё не поддерживают | GCC 16.2.0, Windows: пройдено 54 из 54 тестов в Debug с UBSan и Release, 4 из 4 с настоящим Parser (ffaf3c5), `-fanalyzer` для `semantic.c` без замечаний. Новый тест падает на прежнем коде, тесты обнаружили все 13 намеренно внесённых ошибок. Общая сборка CMake (a516b59) с веткой Umed (1e530fc): 15 из 16, не проходит только `memory.audit`, как и на `develop`. В Linux не проверялось. Поправка: в записях `02d157c` и `ed2e61f` было 51 из 51, в `18d9cb3` 52 из 52 | `e471938` | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | Zaynab: подтвердить, что `stop` и `skip` разрешены в цикле внутри `ensure`; сливать после AST Umed |
| 2026-12-25. Анализатор принимает поля класса `имя = значение` в теле `blueprint` и проверяет имя в `meta=` на узлах Umed (`feature/classes`, 9416ed0) | На ревью. Parser ещё не принимает `meta=`, VM не исполняет классы | GCC 16.2.0, Windows: пройдено 56 из 56 тестов в Debug с UBSan и Release, 4 из 4 с настоящим Parser (ffaf3c5), `-fanalyzer` для `semantic.c` без замечаний. Новый тест падает на прежнем коде, тесты обнаружили все 8 намеренно внесённых ошибок. Общая сборка CMake (a516b59): 15 из 16, не проходит только `memory.audit`, как и на `develop`. В Linux не проверялось | `c17914d` | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | Zaynab: подтвердить правила полей класса; сливать после AST Umed (425ab9a или новее) |
| 2026-12-25. Шаг 1: анализатор принимает встроенное имя `cancel`, которое использует VM из PR 6; добавлены проверки `attempt`, `trigger`, списков, `meta` и `a[0] += 1` с настоящим Parser | На ревью. `cancel` нет в спецификации, нужно решение Zaynab | GCC 16.2.0, Windows, Debug с UBSan и Release: 56 из 56 тестов, 5 из 5 с Lexer (030e36f) и Parser (c6c5b01); из 37 примеров спецификации 25 проходят анализ. Без `cancel` новая проверка падает. Во временной общей сборке вне репозитория (VM 2949185, AST 9416ed0, метаклассы 606dceb, async bfa3b23; поддержка `async` добавлена в копию AST и Parser) прошли 5 наборов тестов VM, работают примеры замыканий, `attempt`, метаклассов и async. В Linux не проверялось | `47bddf7` | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | Ожидает ревью |
| 2026-12-25. Повторная проверка с новой VM (19470c5) и Parser с аннотациями из PR 13 (d158752). Код не менялся | На ревью. VM пока не различает новые ошибки типов из PR 10 и выводит общее сообщение | GCC 16.2.0, Windows, временная общая сборка вне репозитория: AST 9416ed0, метаклассы из `develop` (d9f88dc), async bfa3b23, `is_async` и `await` добавлены в копию AST и Parser. С анализатором bc84057 (UBSan) и с версией PR 10 (15cdcd5) прошли 5 наборов тестов VM и 27 программ через `run` и `exec`. Интеграционные тесты с Parser: 5 из 5, анализ проходят 30 из 37 примеров спецификации. В Linux не проверялось | bc84057 | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | Ожидает ревью |
| 2026-12-26. Проверка с ветками команды без локальных правок: AST 419270b, Parser 29d1776, VM ef50a07, async bfa3b23, `develop` 45ff133. Код не менялся | На ревью | GCC 16.2.0, Windows: 56 из 56 тестов с UBSan, 5 из 5 с Parser (Debug с UBSan и Release), анализ проходят 30 из 37 примеров спецификации. В общей сборке вне репозитория с анализатором из PR 10 (15cdcd5) прошли 5 наборов тестов VM и 32 программы через `run` и `exec`, Debug с UBSan и Release. CLI на Windows собирался с временным заголовком. Конфликтов с ветками команды нет. В Linux не проверялось | f932b4a | [PR 2](https://github.com/Zaynab09/Our_Language/pull/2) | Ожидает ревью |

## Umed

**Ветка** `feature/classes`
**Обязанности** — AST, классы и экземпляры, поиск атрибутов, наследование, дескрипторы и порядок разрешения методов (MRO).

**План реализации**

1. Описать узлы AST и диапазоны исходного текста для парсера и анализатора.
2. Реализовать представление классов, экземпляров и поиск атрибутов.
3. Согласовать MRO и протокол дескрипторов, добавить наследование и проверки поиска.

**Критерии готовности** — Форма AST проверена на примерах; тесты демонстрируют поиск собственного и наследуемого атрибута, согласованный MRO, вызов дескриптора и ошибку отсутствующего атрибута.

**Зависимости** — Zaynab отвечает за парсер, Firuz за позиции токенов, Ibrohim за память, Behruz за анализ и методы, Yahyo за значения, Ziyodullo за создание классов через метакласс.

**Шаг 1** — подготовлен [прототип AST на C17](prototypes/ast/ast.h) по [ТЗ Zaynab](https://github.com/Zaynab09/Our_Language/blob/425d074aef10ec0d55be91223ee693e93566773e/docs/AST_API_PROPOSAL.md). Парсер и анализатор используют общий AST. Чтение аннотаций из исходника остаётся в работе у авторов этих модулей.

**Как создавать и читать узлы AST**

- Фабрика `zy_ast_make` поддерживает 25 видов узлов. Parser заполняет `ZyAstSpec` с нулевой инициализацией, а Visitor и тесты читают те же поля через `zy_ast_view` без копирования. Параметры функции имеют вид `NAME`, тела функций, условий и циклов — `BLOCK`.
- Для `ZY_AST_BLUEPRINT` задайте `as.blueprint.name`, список имён базовых классов `bases` в порядке объявления и `body` вида `BLOCK`. Метод представляется узлом `FUNC`, его первый параметр `this` и обращения к нему — узлами `NAME`. Пример `give this.sound` проверяется в `zy_test_blueprint`.
- Для `ZY_AST_WHEN` задайте `as.when.condition` и `as.when.body`. В `as.when.maybe` передайте список простых узлов `WHEN` в порядке исходника. У каждого свой диапазон от слова `maybe`, условие и блок. Вложенные условия размещайте внутри блока. Если нет `else`, оставьте `as.when.else_body` равным `NULL`. См. [примеры построения](prototypes/ast/test_ast.c).
- У `ZY_AST_UNTIL` поля `as.until.condition` и `as.until.body`. Условие сохраняется без инверсии, тело выполняется, пока оно ложно. Пустая инструкция `null` получает вид `ZY_AST_NULL`, значение `nil` остаётся литералом.
- В `f(x)[0].name` узел `INDEX` хранит вызов и индекс в `as.index.object` и `as.index.index`. Узел `MEMBER` ссылается на результат через `as.member.object`, а `as.member.name` охватывает имя без точки. Оба вида допустимы в выражениях и как цели обычного присваивания.
- Для `[]` и `[x, f(), [1, 2]]` Parser создаёт выражение `ZY_AST_LIST`. Диапазон включает обе скобки. Поле `as.children` хранит выражения в порядке записи. Для пустого списка передайте `{NULL, 0}`. Фабрика копирует массив ссылок. В `visit()` анализатора обойдите `as.children` через `visit_all`, как у `BLOCK`.
- Для `a[f()] += 1` и `g().id **= 2` используйте `ZY_AST_ASSIGN`. В `as.assign.target` передайте один `INDEX` или `MEMBER`, в `as.assign.compound_op` весь `token.span` вместе с `=`, в `as.assign.value` исходную правую часть. Parser проверяет оператор по §6.4. При генерации кода вычислите адрес цели один раз, прочитайте значение и запишите результат по тому же адресу. Для `=` оставьте `compound_op` нулевым. Простое `x += 1` сохраняет прежнюю форму `ASSIGN` с `BINARY`.
- Для `seal x = 10` задайте `as.assign.is_sealed = true`. Целью служит только `NAME`. Анализатору нужно учитывать этот флаг при объявлении имени. Запись в элемент или атрибут объекта не объявляет имя.
- Для `x: whole = 5` запишите диапазон слова `whole` в `as.assign.type_name`. Для параметра `n: whole` используйте `as.name.type_name` узла `ZY_AST_NAME` в `as.func.params`. Его `span` охватывает только `n`. Без аннотации оставьте `type_name` нулевым. Флаг `is_sealed` независим от типа.
- Анализатор может получить `ZyType` через [`zy_type_from_name`](include/zyron/type.h), передав `source + type_name.begin` и `type_name.end - type_name.begin`. Если имя неизвестно, диапазон аннотации указывает место ошибки. Без аннотации действует `ZY_TYPE_DYNAMIC`.
- Для `give a + b` Parser задаёт `kind = ZY_AST_GIVE`, диапазон всей инструкции и `as.single.expr` со ссылкой на узел `a + b`. Как и у `emit`, выражение обязательно. Ошибку `give` вне функции выявляет семантический анализатор.
- Для `async func` задайте `ZY_AST_FUNC` и `as.func.is_async = true`. Диапазон функции начинается со слова `async`, а `as.func.name` охватывает только имя. У обычной `func` после нулевой инициализации флаг равен `false`.
- В `await f() + x` корень выражения — `ZY_AST_BINARY` с оператором `+`. Слева — `ZY_AST_UNARY`, где `as.unary.op` охватывает только `await`, а `as.unary.operand` указывает на вызов `f()`. Справа — имя `x`. Так Parser задаёт порядок `(await f()) + x`.
- [`ZySourceSpan`](include/zyron/source_span.h) хранит `file_id` и диапазон байтов `[begin, end)`. Для `MODULE` Parser задаёт границы всего файла `[0, source_length)`. Дочерние узлы, имена и операторы должны находиться в том же файле внутри родителя. В `ZyAstSpec` можно передавать `token.span` напрямую. При сборке AST добавьте `-Iinclude`. Для работы с диапазонами заголовок лексера не требуется.
- Для одного токена достаточно `op`. Для `not within` Parser сохраняет весь диапазон и задаёт `as.binary.code = ZY_AST_OP_NOT_WITHIN`.
- Контекст компиляции хранит исходник и арену до завершения анализа, генерации байт-кода и диагностики. Фабрика использует `zy_arena_alloc`, копирует временные списки и принимает только ранее созданные узлы той же арены. При отказе она обнуляет результат. Parser прекращает построение, контекст освобождает всю арену.

**Обработка ошибок по [§12.1](docs/LANGUAGE_SPEC.md#121-attempt--rescue--ensure--trigger)**

```zyron
attempt:
    show(divide(10, 0))
rescue:
    show("Error")
ensure:
    show("Finished")

trigger "Division by zero"
```

- В `ZY_AST_ATTEMPT` поле `as.attempt.body` хранит обязательный `ZY_AST_BLOCK` с вызовом `show(divide(10, 0))`. Поля `as.attempt.rescue` и `as.attempt.ensure` ссылаются прямо на блоки с вызовами `show("Error")` и `show("Finished")`. При пропуске одного из них передайте `NULL`. Нужен хотя бы один из двух.
- Диапазоны блоков лежат внутри диапазона инструкции в одном файле и идут в порядке `body`, `rescue`, `ensure`. Конец предыдущего блока может совпасть с началом следующего. Фабрика возвращает `ZY_AST_BAD_INPUT` при пересечении, нарушении порядка или неверном виде узла.
- В `ZY_AST_TRIGGER` поле `as.single.expr` обязательно. В примере оно указывает на строковый литерал. Оба новых вида допустимы в `MODULE` и `BLOCK`. Тип и имя ошибки в `rescue` не предусмотрены.
- В `declare_all` анализатору нужно собрать объявления из всех присутствующих блоков. В `visit` нужно обойти те же блоки и выражение `trigger`. Запрет `give`, `stop` и `skip` внутри `ensure` проверяет анализатор.

**Проверка AST из корня репозитория в Bash**

```bash
out=$(mktemp -d)
flags=(-std=c17 -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow -Iinclude)
cc "${flags[@]}" prototypes/ast/{ast,test_ast}.c -o "$out/ast" && "$out/ast"
cc "${flags[@]}" -DZY_AST_WITH_MEMORY -DZY_AST_WITH_LEXER prototypes/ast/{ast,test_ast}.c \
    src/lexer/lexer.c src/memory/*.c -o "$out/ast-lexer" && "$out/ast-lexer"
```

**Шаги 2–3** — [прототип классов](prototypes/classes/classes.h) и [тесты](prototypes/classes/test_classes.c) по [§11 спецификации](docs/LANGUAGE_SPEC.md#11-классы-и-метаклассы). Порядок поиска, форма конструктора и дескрипторы предложены для согласования с командой.

- `zy_class_new` принимает имя и базовые классы из одной кучи. Первый элемент MRO — сам класс. Для нескольких баз используется C3. Повтор базы и противоречивый порядок дают разные ошибки. `zy_class_define` копирует имя и определение, `zy_class_lookup` возвращает первое определение по MRO без вызова обработчиков.
- `zy_instance_new` вызывает ближайший `init`. Метод получает экземпляр как `this`. У каждого экземпляра свои поля. Для чтения `zy_instance_get` сначала выбирает первое определение в MRO. Если это свойство, срабатывает его getter. В остальных случаях приоритет у поля экземпляра, затем у значения, метода или дескриптора класса. Запись в свойство без setter возвращает `ZY_CLASS_READ_ONLY`. Отсутствующее имя даёт `ZY_CLASS_NO_ATTRIBUTE`.
- Класс, экземпляр и связанный метод начинаются с [`ZyObject header`](include/zyron/value.h). Их виды — `ZY_OBJ_CLASS`, `ZY_OBJ_INSTANCE` и `ZY_OBJ_METHOD`. Для передачи класса и экземпляра в VM используйте `zy_class_value` и `zy_instance_value`.
- Значения атрибутов, замыкания, аргументы и результаты имеют тип `ZyValue`. Для готового значения `a` передайте `.value = a`. Метод, полученный через `zy_instance_get`, вызывается через `zy_attribute_call(method, args, argc, &result)`. При ошибке чтения или вызова результат остаётся прежним.
- [Сборщик мусора](include/memory/gc.h) обходит ссылки на объекты, включая получателя метода и замыкание. Для сохранённого в C значения по стабильному адресу используйте `zy_gc_add_source(heap, &method, zy_attribute_trace)`, а до выхода из области видимости вызовите `zy_gc_remove_root(heap, &method)`. Подключение диспетчеризации вызовов к VM и метаклассам остаётся у авторов этих модулей.

**Метаклассы и передача класса в VM**

- В `blueprint User(meta=Meta):` поле `as.blueprint.meta` содержит узел `ZY_AST_NAME` для `Meta`. В `blueprint Student(User, meta=Audit):` список `bases` содержит только `User`. При отсутствии `meta=` поле равно `NULL`. Поле класса вроде `level = 1` представляется как `ZY_AST_ASSIGN` в блоке тела. Приём таких инструкций анализатором требует отдельного согласования.
- В v0.1 у класса не более одной прямой базы. `zy_class_new` копирует ссылку на её метакласс. Метакласс хранится отдельно от MRO и атрибутов. Сборщик мусора обходит эту ссылку, включая циклы. Существующий C3 остаётся доступен для прототипов без метаклассов.
- В [адаптере Зиёдулло](https://github.com/Zaynab09/Our_Language/blob/cdc1a218d67bfed1836f8f5f99a9232eaa306875/modules/metaclasses/UMED_INTEGRATION.md) VM передаёт `spec.inherited_metaclass = zy_class_metaclass(spec.base)`. Явный `spec.metaclass` должен совпадать с унаследованным или быть его потомком по MRO. При конфликте адаптер возвращает `MetaclassError` до вызова resolver и хуков.
- После успешного `zy_meta_class_create` сразу вызовите `zy_class_set_metaclass(created, spec.metaclass ? spec.metaclass : spec.inherited_metaclass)` до следующей точки сбора мусора. В `cdc1a21` адаптер сам этого ещё не делает. Привязка не выделяет память. Повтор с тем же указателем допустим, другая привязка после первой возвращает `ZY_CLASS_READ_ONLY`. Чужая куча и несовместимая первая привязка дают `ZY_CLASS_BAD_INPUT` без изменения класса.
- При успешной привязке сохраните `zy_class_value(created)` в слоте, видимом GC, и затем один раз вызовите `zy_meta_class_release(heap, created)`. Если привязка или публикация не удалась, снимите внешнюю ссылку без публикации. Если сама фабрика вернула ошибку, она уже сняла временные ссылки. Исходное исключение хука передаёт VM.

**Проверка с настоящим адаптером из корня репозитория в Bash**

```bash
out=$(mktemp -d)
git archive cdc1a218d67bfed1836f8f5f99a9232eaa306875 -- modules/metaclasses | tar -x -C "$out"
m="$out/modules/metaclasses"
cc -std=c17 -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow \
    -Iinclude -Iprototypes/classes -I"$m/include" -DZY_CLASSES_WITH_ADAPTER \
    prototypes/classes/{classes,test_classes}.c src/memory/*.c \
    "$m"/src/{umed_adapter,class_factory,diagnostic}.c -o "$out/classes" && "$out/classes"
cmake -S "$m" -B "$out/build" -DZYRON_VALUE_INCLUDE_DIR="$PWD/include" \
    -DZYRON_UMED_CLASS_INCLUDE_DIR="$PWD/prototypes/classes" -DZYRON_UMED_SOURCE_ROOT="$PWD"
cmake --build "$out/build" && ctest --test-dir "$out/build" -R umed --output-on-failure
```

Для `git archive` нужен коммит `cdc1a21` из `feature/metaclasses`. Если в локальной копии его нет, выполните `git fetch origin feature/metaclasses`. Эта проверка не переключает ветку.

| Дата и выполненная работа | Статус | Тесты и результат | Коммит | PR | Решение Team Lead и ссылка на отзыв |
| --- | --- | --- | --- | --- | --- |
| 2026-12-24 · Шаг 1. Фабрика и чтение AST | Прототип протестирован отдельно | `cc -std=c17 -pedantic-errors -Wall -Wextra -Werror prototypes/ast/ast.c prototypes/ast/test_ast.c -o "${TMPDIR:-/tmp}/zyron-ast" && "${TMPDIR:-/tmp}/zyron-ast"` — код 0. Проверены дерево для `x = 10 + 20` и `show(x)`, вложенные блоки, позиции, порядок и срок жизни списков, BAD_INPUT и OOM. GCC `-fanalyzer`, ASan с проверкой утечек и UBSan прошли без ошибок. | [786bdb6](https://github.com/Zaynab09/Our_Language/commit/786bdb6fbf16a2ec8311ee45fba41474fa169b46) | — | Ожидает ревью |
| 2026-12-24 · Шаг 1. Совместимость с ареной Ibrohim | Тесты AST прошли с [модулем памяти f856e5b](https://github.com/Zaynab09/Our_Language/blob/f856e5b625a9c7c9f74154a08d54037cd2d74312/include/memory/arena.h). `M` — путь к корню этой версии. | `cc -std=c17 -Wall -Wextra -Werror -pedantic-errors -DZY_AST_WITH_MEMORY -I"$M/include" prototypes/ast/ast.c prototypes/ast/test_ast.c "$M/src/memory/allocator.c" "$M/src/memory/arena.c" -o "${TMPDIR:-/tmp}/zyron-ast-memory" && "${TMPDIR:-/tmp}/zyron-ast-memory"` — код 0. После успеха и отказа выделения счётчик живых блоков вернулся к нулю. | [c87ce92](https://github.com/Zaynab09/Our_Language/commit/c87ce92ba4d0b4a2a1d05e28e22129409cbcdeca) | — | Ожидает ревью |
| 2026-12-24 · Шаг 1. Возврат значения через `ZY_AST_GIVE` | Протестировано отдельно и с ареной Ibrohim | `cc -std=c17 -O2 -DNDEBUG -Wall -Wextra -Werror -pedantic-errors prototypes/ast/ast.c prototypes/ast/test_ast.c -o "${TMPDIR:-/tmp}/zyron-ast" && "${TMPDIR:-/tmp}/zyron-ast"` и команда с `ZY_AST_WITH_MEMORY` из предыдущей записи — код 0. Проверены `give a + b` в теле `func add(a, b)`, позиции, недопустимые операнды и отказ выделения. ASan и UBSan прошли без ошибок. | [e2d406b](https://github.com/Zaynab09/Our_Language/commit/e2d406b73af9bbd114bef4412de440b38a284164) | — | Ожидает ревью |
| 2026-12-24 · Шаг 1. Ветвление, `until`, `null`, индексы, атрибуты и `seal` | AST протестирован. Подключение парсера и анализатора ожидается | Команды из записей выше для двух вариантов арены вернули 0 с `-O0 -g`, `-O2 -DNDEBUG` и `-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all -no-pie`. Проверены вложенные `else`, порядок и копирование `maybe`, `seal result = f(x)[0].name`, допустимые цели, неверные узлы, позиции и OOM. GCC `-fanalyzer` прошёл. Пять прежних тестов Behruz прошли с `-Wno-error=switch` для `semantic.c`. При `-Werror` сборка его модуля останавливается на пяти новых видах узлов. | [6562b32](https://github.com/Zaynab09/Our_Language/commit/6562b32f70d9d309f3dda7ed7e79eb6ee0d9c9f6) | — | Ожидает ревью |
| 2026-12-24 · Шаг 1. Общие позиции с [Lexer из PR № 4](https://github.com/Zaynab09/Our_Language/pull/4) | Совместные тесты прошли. `L` — корень версии `a9746b7` лексера | `cc -std=c17 -pedantic-errors -Wall -Wextra -Werror -DZY_AST_WITH_LEXER -I"$L/include" prototypes/ast/ast.c prototypes/ast/test_ast.c "$L/src/lexer/lexer.c" -o /tmp/zy-ast-lexer && /tmp/zy-ast-lexer` — код 0. Для `seal rate = 1.25` проверены позиции после закрытия потока. Пустой EOF отклонён как имя. Оба порядка подключения заголовков прошли. | [d35651f](https://github.com/Zaynab09/Our_Language/commit/d35651feac7e3661ddc7ef9efc6c59b0cb677c68) | — | Ожидает ревью |
| 2026-12-24 · Шаг 1. Объявление класса и метод с `this` | Предложение для Parser | Обе команды сборки AST выше с лексером и без него прошли, в том числе с ареной `23518ec` и ASan/UBSan. Проверены порядок и копирование баз, класс без предков, неверные имя, база, арена и тело. Вне репозитория проверен пример `x = 10 + 20` и `show(x)` через Lexer, [парсеры](https://github.com/Zaynab09/Our_Language/tree/98278d4f2680645c6307f67c8f10d767061081b2/prototypes/parser), тестовое преобразование дерева, AST и [анализатор](https://github.com/Zaynab09/Our_Language/pull/2). Шесть тестов Behruz `b91a095` прошли с `-Wno-error=switch` у `semantic.c`. Обработка шести новых видов и флага `is_sealed` в анализаторе ожидается. | [ed9b38c](https://github.com/Zaynab09/Our_Language/commit/ed9b38c6b8edaeb7070a0f2cec505981afa547fa) | — | Ожидает ревью |
| 2026-12-24 · Шаг 2. Класс, экземпляр, поля и методы | Прототип протестирован с [памятью 23518ec](https://github.com/Zaynab09/Our_Language/tree/23518ec5ffefe512966ba4899963b8c5b3a16c06/include/memory). `M` — путь к корню этой версии | `cc -std=c17 -pedantic-errors -Wall -Wextra -Werror -O2 -DNDEBUG -I"$M/include" prototypes/classes/classes.c prototypes/classes/test_classes.c "$M/src/memory/allocator.c" "$M/src/memory/heap.c" "$M/src/memory/gc.c" -o /tmp/zy-classes && /tmp/zy-classes` — код 0. Проверены `User("Ali")`, результат `Hello Ali`, унаследованный `init`, привязка `this`, отдельные поля и отсутствие атрибута. | [bf94d9f](https://github.com/Zaynab09/Our_Language/commit/bf94d9f4a62c35f806c2e6d05569709dd15f86b3) | — | Ожидает ревью |
| 2026-12-24 · Шаг 3. C3, наследование и дескрипторы | Контракт предложен для согласования | Команда шага 2 с заменой `-O2 -DNDEBUG` на `-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all -no-pie` вернула 0. Пройдены шесть групп тестов, включая ромб, конфликт MRO, переопределение метода, чтение и запись свойств, циклические ссылки, сборку мусора при вызове и нехватку памяти. В дополнительной проверке 15 000 иерархий совпали с эталонным C3, включая 3435 конфликтов и 1002 повтора базы. | [bf94d9f](https://github.com/Zaynab09/Our_Language/commit/bf94d9f4a62c35f806c2e6d05569709dd15f86b3) | — | Ожидает ревью |
| 2026-12-24 · Шаг 1. Общий `ZySourceSpan` из [PR № 4](https://github.com/Zaynab09/Our_Language/pull/4) | Проверено с лексером и без него | `cc -std=c17 -pedantic-errors -Wall -Wextra -Werror -Wconversion -Wshadow -Iinclude -O2 -DNDEBUG prototypes/ast/ast.c prototypes/ast/test_ast.c -o /tmp/zyron-ast-span && /tmp/zyron-ast-span` — код 0. Проверены все 6 порядков подключения заголовков, сохранение `file_id`, `begin` и `end`. Прошли 33 теста из PR № 2. Только для `semantic.c` использован `-Wno-error=switch` из-за шести новых узлов. Интеграция с памятью `807641a`, анализатором `b91a095` и лексером `b441c4d` прошла с оптимизацией и ASan/UBSan. Проверены 6 программ и 131 отказ выделения памяти, утечек нет. | [3b7d26e](https://github.com/Zaynab09/Our_Language/commit/3b7d26e2c051283da1e3e078837ba487c3efe5fc) | — | Ожидает ревью |
| 2026-12-25 · Аннотации присваиваний и параметров, завершение перехода на `ZySourceSpan` | Проверено с лексером, ареной и типами из `develop` | `cc -std=c17 -Iinclude -O2 -DNDEBUG -DZY_AST_WITH_MEMORY -DZY_AST_WITH_LEXER -DZY_AST_WITH_TYPES prototypes/ast/{ast,test_ast}.c src/lexer/lexer.c src/{memory,collections,runtime}/*.c -lm -o /tmp/zy-typed-ast && /tmp/zy-typed-ast` — код 0. Проверены `x: whole = 5`, `func f(n: whole)`, `seal`, отсутствие типа, неизвестный тип и ошибочные диапазоны. В отдельной проверке анализатор `69b3a2e` получил имена `x` и `n` без аннотаций. Парсер `ffaf3c5` пока останавливается на двоеточии. | [003b1a7](https://github.com/Zaynab09/Our_Language/commit/003b1a7be4078c699897a2b476eae4bbadd8a6ee), [039240d](https://github.com/Zaynab09/Our_Language/commit/039240d716a380e55989f7e1ccf726055bfe06fe), [aa06359](https://github.com/Zaynab09/Our_Language/commit/aa06359f3cca990e2ef7bec6166bb10a9d137d2b) | — | Ожидает ревью |
| 2026-12-25 · Классы, экземпляры и связанные методы на `ZyObject` и `ZyValue` | Проверено с [Value из PR № 7](https://github.com/Zaynab09/Our_Language/pull/7) | `cc -std=c17 -Iinclude -O2 -DNDEBUG -DZY_CLASSES_WITH_VALUE prototypes/classes/{classes,test_classes}.c src/{memory,collections,runtime}/*.c -lm -o /tmp/zy-typed-classes && /tmp/zy-typed-classes` — код 0. Проверены все виды значений, наследование, свойства, сборка мусора внутри вызова, объекты из другой кучи и OOM. В общей сборке с CMake `a516b59`, модулями из `f38d413` и функциями `69b3a2e` прошли 17 из 17 тестов в каждом режиме (Debug, Release, ASan и UBSan вместе). Тест итераторов `ffaf3c5` прошёл с заменой `.value = a.as.object` на `.value = a` во временной копии. | [6a8236c](https://github.com/Zaynab09/Our_Language/commit/6a8236c70b1f2cb748d226544785f83cedfe73ef) | — | Ожидает ревью |
| 2026-12-25 · [Запрос Parser](https://github.com/Zaynab09/Our_Language/blob/ffaf3c5c12b3bacf2581ce48ed25cb8722236f48/DEVELOPMENT_LOG.md#L136) по литералам списков и составным присваиваниям | AST готов к ревью. Требуется подключение в Parser, Semantic и Codegen | `cc -std=c17 -Wall -Wextra -Werror -Wconversion -Wshadow -pedantic-errors -Iinclude -DZY_AST_WITH_MEMORY -DZY_AST_WITH_LEXER prototypes/ast/{ast,test_ast}.c src/lexer/lexer.c src/memory/*.c -o /tmp/zy-ast-lists && /tmp/zy-ast-lists` — код 0. Проверены пустые и вложенные списки, порядок элементов, копирование, 7 операторов для обеих целей, ошибки и OOM. С CMake `a516b59` прошло 10/10 тестов в каждом режиме (Debug, Release, ASan и UBSan вместе). В [Semantic](https://github.com/Zaynab09/Our_Language/blob/69b3a2e3e31f0601b0540805cb29a1b13f731a4a/src/compiler/semantic.c#L266) нужен `case ZY_AST_LIST:` перед `case ZY_AST_BLOCK:`, иначе срабатывает `-Werror=switch`. С этой строкой во временной копии прошло 17/17 тестов. С пробным подключением Parser `ffaf3c5` отдельно проверены 28 составных присваиваний, три ошибки имён и шесть ошибок синтаксиса. | [5b22d67](https://github.com/Zaynab09/Our_Language/commit/5b22d674be4d7b78d48ac90d9722f5dd2031509f) | — | Ожидает ревью |
| 2026-12-25 · Инструкции `ZY_AST_ATTEMPT` и `ZY_AST_TRIGGER` | AST протестирован. В [PR № 2](https://github.com/Zaynab09/Our_Language/pull/2) на `9483c96` для строгой сборки нужны две новые ветви `switch` в `visit` | Обе команды выше завершились с кодом 0 на GCC 14.2. Проверены три сочетания блоков, вложенность, диапазоны, ошибки ввода, отказ выделения памяти и передача проверки выходов из `ensure` анализатору. С CMake из [PR № 5](https://github.com/Zaynab09/Our_Language/pull/5) на `a516b59` прошли 10/10 тестов в каждом режиме (Debug, Release и ASan вместе с UBSan). С пробным обходом узлов во временной копии анализатора прошли 17/17 тестов, с пробным подключением парсера — 18 дополнительных проверок. | [90a48c9](https://github.com/Zaynab09/Our_Language/commit/90a48c9c2540e685ad0b7ab960b2009b9be292e8) | — | Ожидает ревью |
| 2026-12-25 · `meta=`, хранение и наследование метакласса, проверка с адаптером | Готово к ревью. Вызов getter и setter в VM остаётся за интеграцией | GCC 14.2, C17. Сборка выше прошла, включая 7/7 проверок `umed`. В Debug, Release и ASan с UBSan прошли 10/10 тестов ветки, 17/17 с [PR № 2](https://github.com/Zaynab09/Our_Language/pull/2) на `fbe0a09` без правок и 21/21 метаклассов с двумя нативными целями Umed и Value. Статические проверки адаптера прошли 8/8. Проверены MRO, конфликт до хуков, сохранение ошибки, отказ выделения, корни и сборка циклов GC. | [425ab9a](https://github.com/Zaynab09/Our_Language/commit/425ab9acd43fe9e252c04d7bd24fb1cec4643ab1) | — | Ожидает ревью |
| 2026-12-25 · Шаг 1. Флаг `is_async` и представление `await` | Готово к ревью | Обе команды проверки AST выше прошли. С GCC 14.2 прошли 9/9 запусков AST, включая ASan/UBSan. В отдельной сборке с Parser `c6c5b01` и только правками Parser из `tools/execution-async.patch`, Semantic `bc84057` и VM `19470c5` команда `ctest --test-dir build --output-on-failure` дала 79/79 в Debug и Release, 78/79 с санитайзерами. В `parser.syntax` тест `blueprint_meta` теряет 672 байта и на прежнем AST `9416ed0`. При `f() = 40` и `x = 2` исходник и байткод дали 42. | [d7c8fbe](https://github.com/Zaynab09/Our_Language/commit/d7c8fbe693f30088dbea4ae99e1a2f40f4509c93) | — | Ожидает ревью |

## Ziyodullo

**Ветка** `feature/metaclasses`
**Обязанности** — Метаклассы, фабрика классов, протокол типов, система ошибок и диагностики.

**План реализации**

1. Согласовать категории ошибок, позиции и формат диагностических сообщений.
2. Описать фабрику классов и интерфейс протокола типов.
3. Реализовать создание классов через метакласс и передачу ошибок вызывающему коду.

**Критерии готовности** — Проверены создание класса через фабрику, согласованный сценарий метакласса, ошибочное объявление и сохранение позиции ошибки.

**Зависимости** — Umed — классы и AST; Yahyo — типы; Firuz и Zaynab — позиции; Yusuf — ошибки исполнения.

**Статус** — 19/19 автономных наборов, 22/22 реальных интеграционных (включая async rescue) и 4/4 тестовых программы Shohrux прошли в Debug и Release. Подключение языковых хуков и attempt/rescue в основной VM, сквозная приёмка и ревью ещё впереди.

| Дата и выполненная работа | Статус | Тесты и результат | Коммит | PR | Решение Team Lead и ссылка на отзыв |
| --- | --- | --- | --- | --- | --- |
| 2026-12-24 — шаги 1–3: модуль C17 `modules/metaclasses` (позиции и диагностика, протокол типов, фабрика классов и предварительные hooks, тестовые сценарии, документация API) | Реализован прототип; не проверено | `git diff --check` — без замечаний; UTF-8 и пробелы проверены в 10 новых файлах, Python/pycparser — синтаксический разбор 4 единиц трансляции с упрощённой предобработкой успешен (не сборка). Сборка/CTest заблокированы: `Get-Command cmake,ctest,gcc,clang,cl` не обнаружил инструменты; WSL недоступен. Команды сборки описаны в `modules/metaclasses/README.md`. Сквозные тесты ожидают VM и общего класса. | Локально, без коммита | — | Ожидает согласования API и ревью Zaynab |
| 2026-12-24 — попытка подготовить инструменты сборки и запустить тесты | Заблокировано | `winget --version` не запускается в текущей среде; `python -m pip install --target … cmake ninja ziglang` завершился ошибкой DNS (`getaddrinfo failed`); Docker Engine недоступен. Компиляция и CTest не запущены. | Локально, без коммита | — | Ожидает доступных C17/CMake инструментов |

| 2026-12-24 — зафиксированы 16 выбранных решений feature/metaclasses (включая meta=Meta, KeyError, CancelledError); расширена диагностика, добавлены отображение 16 имён fault, ограничение одиночного наследования и тестовые сценарии | Реализовано локально, не проверено компиляцией | Python/pycparser 3.00 — синтаксический разбор 4 единиц трансляции успешен с упрощённой предобработкой; UTF-8 и концевые пробелы проверены; git diff --check без замечаний. C17-компилятор и CMake/CTest недоступны; интеграция Parser/VM/GC и преобразования типов не реализованы. | Локально, без коммита | — | Ожидает подтверждения и ревью Team Lead |

| 2026-12-24 — расширены нативные тесты: шесть отдельных CTest-наборов; проверки граничных размеров буферов, Unicode-координат, недопустимых типов, rollback, одного базового класса и ошибочных callbacks; добавлены четыре статических теста согласованности спецификации/API | Тесты написаны, статические проверки пройдены; CTest не запущен | python -B -m unittest discover -s modules/metaclasses/tests -p test_contracts.py -v — 4/4 OK; pycparser — синтаксический разбор 4 единиц трансляции с упрощённой предобработкой OK; git diff --check — OK. CMake и C17-компилятор не найдены, WSL E_ACCESSDENIED, Docker Engine недоступен. | Локально, без коммита | — | Ожидает нативной сборки и ревью |

| 2026-12-24 — повторная попытка запуска нативных тестов после запуска Docker Desktop | Заблокировано | docker info и docker image ls — permission denied при подключении к npipe:////./pipe/dockerDesktopLinuxEngine. Компиляция и CTest не запускались. | Локально, без коммита | — | Требуется доступ к Docker Engine из пользовательского терминала |

| 2026-12-24 — запуск Docker-контейнера gcc:14 для C17-тестов | Заблокировано | docker run с read-only bind mount — permission denied при подключении к Docker Engine (код 1); повторно запущены статические тесты Python — 4/4 OK, git diff --check — OK. Нативные тесты не выполнялись. | Локально | — | Требуется доступ из пользовательского терминала |

| 2026-12-24 — попытка локальной установки C17/CMake | Заблокировано | winget --version — запуск запрещён; pip install --target TEMP cmake — нет доступных версий; HTTPS запросы к pypi.org, github.com и cmake.org — неизвестный хост (DNS). Локальные установщики не найдены. Нативные тесты не запускались. | Локально | — | Требуется доступная установка GCC/CMake/Ninja (например MSYS2 UCRT64) |

| 2026-12-25 — этап 4: прочитан контракт Yahyo VALUE_API.md (feature/value-object, a025641) и enum из value.h (7130bef), реализован zy_error_from_value_status для 11 статусов; добавлены OverflowError, RecursionError и внутренний fallback; тип обогащённой позиции переименован в ZyDiagnosticSpan для совместимости с общим ZySourceSpan | Реализовано локально, статические проверки пройдены, интеграция не проверена | python -B -m unittest discover -s modules/metaclasses/tests -p test_contracts.py -v — 5/5 OK; pycparser — синтаксический разбор 5 единиц трансляции с тестовым enum и упрощённой предобработкой OK; добавлен 7-й набор CTest value_status. Нативный запуск и сборка с реальным shared Value API не выполнены (GCC/CMake и общий заголовок отсутствуют локально). VM fault/GC — следующий этап. | Локальные изменения, без нового коммита | — | Требуется ревью, синхронизация feature-ветки и нативная сборка |


| 2026-12-25 — attempt/rescue: по FUNCTIONS_API.md Behruz (02d157c) и общему Value/Heap API реализован GC-объект ZyFault, преобразование статуса Value в fault, повторный trigger с сохранением идентичности, обработка OOM без рекурсивного выделения; создан FAULT_API.md с контрактом передачи в zy_call_unwind и правилами ensure | Реализовано локально; сквозная интеграция не проверена | Python static 6/6 OK; pycparser — 8 единиц трансляции с упрощённой предобработкой и fixture-заголовками OK; 3 новых CTest-набора fault_create, fault_trigger, fault_value (всего 10) написаны, но не запускались: GCC/CMake отсутствуют, Docker Engine недоступен. | Локально, без коммита | — | Требуется push из пользовательского терминала, ревью Behruz/Yusuf и проверка с настоящим GC/VM. Категория текстового trigger (RuntimeError) предложена, не утверждена. |


| 2026-12-25 — неявные преобразования: сверены утверждённые правила VALUE_API.md (develop, разделы 1 и 5); локальный протокол приведён к whole → real (с разрешённым округлением), whole-литерал → octet 0–255 отдельно; устранён конфликт имён с общим type.h (префикс zy_meta_type_/ZY_META_TYPE_); добавлен адаптер к реальным zy_type_coerce/zy_type_coerce_literal, TYPE_API.md и 3 набора тестов | Реализована интеграционная граница локально | 7/7 статических тестов Python OK; pycparser с упрощённой предобработкой — 11 единиц трансляции OK; 13 CTest-наборов подготовлены, не запускались (GCC/CMake недоступны, Docker Engine не запущен); опциональный интеграционный CTest требует реальной библиотеки Value API. | Локальные изменения, без коммита | — | Требуется нативный запуск, push и проверка интеграции Behruz/Yusuf с общим type.h. |


| 2026-12-25 — интеграция метаклассов с Umed: проверены prototypes/classes/classes.h и classes.c (6a8236c) в feature/classes, реализован umed_adapter для настоящих zy_class_new/zy_class_define/MRO, удержания base/meta/namespace и provisional class на GC, resolver-границы и rollback; создан UMED_INTEGRATION.md | Реализована нативная граница локально; языковой resolver и реальная интеграция VM ещё не готовы | 8/8 статических тестов Python OK; pycparser синтаксический разбор 14 единиц трансляции с fixture и упрощённой предобработкой OK; 4 новых CTest-набора (всего 17) и дополнительный совместный тест с реальными classes.c/GC подготовлены, но не запускались: GCC/CMake отсутствуют, Docker Engine недоступен. | Локальные изменения, без коммита | — | Требуется согласование resolver, правил наследования метакласса и соответствий статусов класса с Umed/Zaynab/Yusuf, интеграционная сборка и push. |


| 2026-12-25 — уточнение Yusuf по 13 рекомендациям: адаптер принимает inherited_metaclass от VM, допускает замену только тем же метаклассом или потомком (MRO), отклоняет конфликт до resolver/хуков; добавлен общий zy_meta_class_status_error для всех статусов Umed; UMED_INTEGRATION.md описывает вызов VM, GC-публикацию и сохранение идентичности исходного fault | Реализовано локально; хранение метакласса в ZyClass требует интерфейса Umed, привязка языковых хуков — Yusuf | 8/8 статических тестов OK; 2 дополнительных CTest-набора (всего 19) написаны, нативные не запускались | Локально, без коммита | — | Yusuf согласовал предложения; требуется подтверждение Umed/Team Lead, push и совместная нативная проверка. |

| 2026-12-25 — нативный запуск тестов Windows x64 без Docker/CMake через Clang 20.1.3 (Windhawk); добавлен tests/run_native.py | Автономные тесты проверены | 19/19 PASS в Debug (-O0) и 19/19 PASS в Release (-O2), C17, -Wall -Wextra -Wpedantic -Werror. Собраны четыре программы и напрямую запущены все стандартные наборы CTest; сам CTest и интеграция с настоящими Value/classes/GC/VM не запускались. Статические тесты Python — 8/8 OK. | Локальные изменения | — | Ожидаются совместная интеграция и ревью. |

| 2026-12-25 — интеграция с Umed (9416ed0, API 425ab9a), Value/GC и кадрами Behruz (987f75c): подключены zy_class_metaclass/zy_class_set_metaclass, автоматическое наследование, GC-трассируемая привязка до after_create; добавлены четыре реальных Fault/Frame теста, включая передачу исходного fault из after_create после отката; run_integration.py и INTEGRATION_TESTS.md | Наш C API проверен с реальными зависимостями | Windows x64, Clang 20.1.3 C17, -Werror: 19/19 автономных и 13/13 интеграционных в каждом режиме Debug/Release; Python 8/8. Снимки веток скачаны отдельно, чужие файлы не изменены. CTest и сквозные программы в VM не запускались. | Локальные изменения | — | Yusuf: resolver, публикация и handler-таблицы; Team Lead: ревью, подтверждение текстового trigger и слияние. |

| 2026-12-25 — Umed сообщил о совместимости адаптера и результате 32/32; проверен Async API Shohrux (`feature/async`, c722ad8) с текущим Fault API и `frame.c`/`suspend.c` Behruz (987f75c) | Совместимость Fault с async подтверждена на C API; прямой rescue при отмене остаётся открытым | `test_async_fault.c`: Debug/Release PASS (Clang C17; для отсутствующей финальной новой строки в async_frame.c разрешено предупреждение). Дополнительный локальный сценарий прямого await отменённой задачи: callback получает ZY_CANCEL, ip=1 вместо handler target=9; zy_async_fault создаёт CancelledError, но сам не вызывает unwind. | Проверка локально, чужой код не изменялся | — | Согласовать с Shohrux/Yusuf нормализацию сигнала отмены перед обработчиком, сохранение исходного fault и выполнение ensure; не считать сквозную VM проверенной. |

| 2026-12-25 — реализован zy_async_rescue (Async API Shohrux c722ad8): нормализация сигналов, CancelledError в ближайшем rescue, повторный trigger с идентичностью, ensure/rethrow/replacement через handler, границы корутин, защита от внутренних ошибок и OOM. Добавлены ASYNC_RESCUE_API.md, опциональная CMake сборка и тесты | C API реализован с реальным scheduler, VM handoff описан | Debug и Release: автономные 19/19, реальные 22/22 (13 + 9 async rescue), upstream Shohrux 4/4 (включая стресс 10000 задач); Python 9/9. Clang C17, единственное предупреждение upstream — нет финальной новой строки. Сквозные .zy не выполнялись. | Локальные изменения | — | Shohrux/Yusuf: согласовать opt-in патч для единой диспетчеризации, мягкую отмену и интеграцию ensure в основной VM; Nozim: общий CMake/CTest. |

| 2026-12-25 — подготовлен совместимый opt-in патч Shohrux `modules/metaclasses/patches/async-callback-rescue-opt-in.patch` для обработки всех входных сигналов через единый VM dispatcher (в старых callbacks поведение не изменяется) | Предложение проверено на отдельной копии c722ad8 | git apply --check OK; Debug/Release 26/26 реальных запусков на копии с патчем; включая идентичность Fault, отказ ловить внутренний nil и старые тесты Shohrux. Чужая ветка не изменена. | Локально | — | Shohrux/Yusuf: проверить и принять opt-in контракт. |

## Nozim

**Ветка** `feature/concurrency`
**Обязанности** — Конкурентное выполнение, безопасность потоков, блокировки, сборка CMake и тесты CTest.

**План реализации**

1. Настроить сборку C17 и регистрацию тестов в CTest.
2. Описать разделяемое состояние, владельцев блокировок и порядок захвата.
3. Добавить синхронизацию и проверить конкурентный доступ.

**Критерии готовности** — Чистая сборка и CTest воспроизводятся по указанным командам; тест совместного доступа проверяет сохранность данных и завершение потоков.

**Зависимости** — Yusuf — состояние VM; Ibrohim — куча и GC; Shohrux — граница между потоками и задачами, команды CI.

**Статус шагов 1–3** — запланированы.

| Дата и выполненная работа | Статус | Тесты и результат | Коммит | PR | Решение Team Lead и ссылка на отзыв |
| --- | --- | --- | --- | --- | --- |
| Записей пока нет | План | Нет результатов | — | — | Ожидает сдачи |

## Shohrux

**Ветка** `feature/async`
**Обязанности** — Асинхронная среда исполнения, корутины, цикл событий, планировщик задач и GitHub Actions.

**План реализации**

1. Подключить в GitHub Actions согласованные команды сборки и тестов.
2. Описать состояния задачи, приостановку и возобновление корутины.
3. Реализовать цикл событий, планирование задач и передачу результата или ошибки через await.

**Критерии готовности** — CI выполняет сборку и тесты на PR; тесты подтверждают прогресс двух задач, возобновление ожидающей корутины и передачу ошибки.

**Зависимости** — Nozim — CMake, CTest и потокобезопасность; Zaynab и Behruz — приостановленные кадры; Yusuf — VM; Ibrohim — корни задач.

**Статус шагов 1–3** — запланированы.

| Дата и выполненная работа | Статус | Тесты и результат | Коммит | PR | Решение Team Lead и ссылка на отзыв |
| --- | --- | --- | --- | --- | --- |
| Записей пока нет | План | Нет результатов | — | — | Ожидает сдачи |
