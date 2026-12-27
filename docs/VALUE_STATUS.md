# Модуль значений: состояние и интеграция

Автор — Yahyo. Ветка `feature/value-object`, состояние на 2026-12-25. Правила языка и интерфейс описаны в [VALUE_API.md](VALUE_API.md), история проверок — в [журнале](../DEVELOPMENT_LOG.md#yahyo).

## Готово

| Часть | Где |
| --- | --- |
| `ZyValue`, заголовок `ZyObject`, равенство, хеш, истинность | [value.h](../include/zyron/value.h), [value.c](../src/runtime/value.c) |
| Точное сравнение `whole`, `real` и `octet` | [number.c](../src/runtime/number.c) |
| Арифметика, сравнения, биты, сдвиги | [operations.h](../include/zyron/operations.h), [operations.c](../src/runtime/operations.c) |
| Объект `text`, склейка, текст для `show` | [text.h](../include/zyron/text.h), [text.c](../src/runtime/text.c), [show.c](../src/runtime/show.c) |
| Сравнение, хеш, истинность коллекций, функции для `ZyItemType` | [collection.h](../include/zyron/collection.h), [collection.c](../src/runtime/collection.c) |
| Преобразования `whole(value)`, `real(value)` | [conversion.h](../include/zyron/conversion.h), [conversion.c](../src/runtime/conversion.c) |
| Проверка аннотаций | [type.h](../include/zyron/type.h), [type.c](../src/runtime/type.c) |

## Интеграция в этой ветке

| Часть | Состояние |
| --- | --- |
| Проверка типов в анализаторе | [Анализатор](../src/compiler/semantic.c) проверяет известные типы, конфликты аннотаций и диапазон литералов `octet`. |
| Проверка типов в программах `.zy` | [Парсер](../prototypes/parser/descent.c) передаёт аннотации в AST, VM проверяет значения при выполнении. |
| `vector[whole]` | [Пример](../examples/execution/vector.zy) запускается через `run` и `compile → exec`. Запись `vector[T]` предложена к согласованию в [PR №21](https://github.com/Zaynab09/Our_Language/pull/21). |

## Как подключить

1. **Память (PR 1) и коллекции (PR 4) уже в `develop`.** Они влиты и в эту ветку, тесты собираются с ними.
2. **Value тоже в `develop` (PR 7).** Берите `include/zyron/value.h` оттуда, свои копии не нужны.
3. **Свой объект в куче.** Если он попадает в `ZyValue`, первым полем поставьте `ZyObject` и заполните `kind`. Без этого функции модуля прочитают неверный вид объекта. Заголовок уже есть у ячеек и замыканий (Behruz) и у коллекций (Ibrohim). В классах, экземплярах и связанных методах (Umed) он есть с `6a8236c`, ветка `feature/classes`.
4. **Коллекции.** Для `ZyValue` создавайте их с `zy_value_item_type()` из `collection.h`. Для `span` используйте `ZySpanObject`.
5. **Ошибки.** Проверяйте `ZyValueStatus` после каждого вызова. При ошибке результат не записывается.
6. **Имена.** `ZySourceSpan` заменяет `ZySpan` (место в исходном тексте). `ZyValue` не переименовывался.

Пример для VM:

```c
ZyValue sum;
ZyValueStatus status = zy_value_binary(heap, ZY_BINARY_ADD, zy_whole(10), zy_whole(20), &sum);
/* ZY_VAL_OK, sum — whole 30 */
```

## Проверки

```sh
git fetch origin
bash tests/value/run.sh release
bash tests/value/run.sh undefined
bash tests/value/run.sh sanitize
```

- `release`, `undefined` и `sanitize` проходят на GCC 16.2.1, Linux.
- Для `sanitize` нужны библиотеки ASan и UBSan. В Fedora их ставит `sudo dnf install libasan libubsan`.
- Тесты Behruz (closure, functions, suspend) и Shohrux (async_frame) проходят с этой версией.
- С коллекциями Ibrohim (`5ffa8d0`) проверены сборка мусора, сравнение и вывод, ASan и UBSan ошибок не нашли.

## Нужно от команды

- [x] Zaynab: правила значений, операций, преобразований и ошибок.
- [x] Zaynab: оставшиеся правила в [VALUE_API.md](VALUE_API.md), утверждены 2026-12-25.
- [x] Zaynab: финальное ревью, модуль принят 2026-12-25.
- [x] Ibrohim: `ZyObject` в `ZyManagedCollection`.
- [x] Ibrohim: общий `zy_value_item_type()` вместо `zy_gc_value_items()` (`4348ac7`).
- [x] Behruz: `ZyObject` в `ZyCell` и `ZyClosure`.
- [x] Behruz: переход на `ZySourceSpan` (`bf2be88`).
- [x] Umed: `ZySourceSpan` в AST.
- [x] Umed: тип в присваивании и параметрах (`003b1a7`), `ZyObject` и `ZyValue` в классах, экземплярах и методах (`6a8236c`). Ветка `feature/classes`, PR ещё нет.
- [ ] Zaynab: разбор аннотаций `x: whole` в парсере.
- [ ] Behruz: вызов `zy_type_from_name`, `zy_type_check` и `zy_type_coerce_literal` в анализаторе.
- [x] Firuz: правила равенства и хеша, ошибки в `equal` и `hash`.
- [x] Yusuf: операции, текст и вывод в VM (`d269643`).
- [x] Yusuf: `CHECK_TYPE`, `RecursionError` и `TypeError` в VM (`89a37d9`, PR 6).
- [x] Ziyodullo: `zy_error_from_value_status()` и объект `Fault` (`ac8e182`, ветка `feature/metaclasses`, PR ещё нет).
