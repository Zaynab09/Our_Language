# Модуль значений: состояние и интеграция

Автор — Yahyo. Ветка `feature/value-object`, состояние на 2026-12-24. Правила языка и интерфейс описаны в [VALUE_API.md](VALUE_API.md), история проверок — в [журнале](../DEVELOPMENT_LOG.md#yahyo).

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
| Проверка типов и операции во время выполнения | VM |
| `vector[whole]` и другие параметры типов | Отдельного этапа |

## Как подключить

1. **Сначала PR 1 (память) и PR 4 (коллекции).** Без них модуль не собирается. Тестовый скрипт временно берёт их из веток авторов.
2. **Конфликт в `include/zyron/value.h`.** В `feature/functions-closures` лежит более старая копия. При слиянии оставьте файл из `feature/value-object`.
3. **Свой объект в куче.** Если он попадает в `ZyValue`, первым полем поставьте `ZyObject` и заполните `kind`. Без этого функции модуля прочитают неверный вид объекта. В `ZyCell` и `ZyClosure` он уже есть. В `ZyManagedCollection` (Ibrohim) его нужно поставить вместо `ZyCollectionKind`, сразу за ним должен идти `container`, как в `ZyCollection`.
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

- `release` и `undefined` проходят на GCC 16.2.1, Linux.
- `sanitize` ещё не запускался: в системе автора нет библиотек ASan и UBSan. В Fedora их ставит `sudo dnf install libasan libubsan`.
- Тесты Behruz (closure, functions, suspend) и Shohrux (async_frame) проходят с этой версией.
- Во временной копии прототипа Ibrohim с `ZyObject` вместо `ZyCollectionKind` коллекции переживают сборку мусора, сравниваются и выводятся. Утечек нет.

## Нужно от команды

- [x] Zaynab: правила значений, операций, преобразований и ошибок.
- [ ] Zaynab: ревью и оставшиеся пункты «новое» в [VALUE_API.md](VALUE_API.md). Они уже реализованы так, как там описаны.
- [ ] Ibrohim: слияние PR 1, `ZyObject` вместо `ZyCollectionKind` в `ZyManagedCollection`.
- [x] Behruz: `ZyObject` в `ZyCell` и `ZyClosure`.
- [ ] Behruz: переход на `ZySourceSpan`, обновление копии `value.h`.
- [ ] Umed: тип в присваивании и параметрах, `ZyObject` и `ZyValue` в классах и экземплярах.
- [x] Firuz: правила равенства и хеша, ошибки в `equal` и `hash`.
- [ ] Yusuf: инструкция проверки типа в VM.
- [ ] Ziyodullo: перевод `ZyValueStatus` в `fault`, `ZY_VAL_BAD_VALUE` — в `ValueError`.
