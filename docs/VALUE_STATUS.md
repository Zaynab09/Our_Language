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

## Не готово

| Часть | Чего ждёт |
| --- | --- |
| Проверка типов в анализаторе | Поля типа в AST и разбора аннотаций |
| Проверка типов во время выполнения | Инструкции в VM. Операции, текст и вывод VM уже использует |
| `vector[whole]` и другие параметры типов | Отдельного этапа |

## Как подключить

1. **Память (PR 1) и коллекции (PR 4) уже в `develop`.** Они влиты и в эту ветку, тесты собираются с ними.
2. **`include/zyron/value.h` есть только здесь.** Behruz удалил свою копию (`a7e4239`), конфликта при слиянии не будет.
3. **Свой объект в куче.** Если он попадает в `ZyValue`, первым полем поставьте `ZyObject` и заполните `kind`. Без этого функции модуля прочитают неверный вид объекта. Заголовок уже есть у ячеек и замыканий (Behruz) и у коллекций (Ibrohim). В `ZyClass` и `ZyInstance` (Umed) его пока нет.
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
- [ ] Zaynab: финальное ревью.
- [x] Ibrohim: `ZyObject` в `ZyManagedCollection`.
- [ ] Ibrohim: замена `zy_gc_value_items()` на `zy_value_item_type()`, чтобы адаптер был один.
- [x] Behruz: `ZyObject` в `ZyCell` и `ZyClosure`.
- [ ] Behruz: переход на `ZySourceSpan`.
- [x] Umed: `ZySourceSpan` в AST.
- [ ] Umed: тип в присваивании и параметрах, `ZyObject` и `ZyValue` в классах и экземплярах. Виды `ZY_OBJ_CLASS`, `ZY_OBJ_METHOD` и `ZY_OBJ_INSTANCE` готовы.
- [x] Firuz: правила равенства и хеша, ошибки в `equal` и `hash`.
- [x] Yusuf: операции, текст и вывод в VM (`d269643`).
- [ ] Yusuf: инструкция проверки типа в VM. `ZY_VAL_TOO_DEEP` — в `RecursionError`, `ZY_VAL_UNHASHABLE` — в `TypeError`: сейчас оба дают `ValueError`.
- [ ] Ziyodullo: перевод `ZyValueStatus` в `fault`, `ZY_VAL_BAD_VALUE` — в `ValueError`.
