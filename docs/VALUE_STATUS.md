# Модуль значений: состояние и интеграция

Автор — Yahyo. Ветка `feature/value-object`, состояние на 2026-12-24. Правила языка и интерфейс описаны в [VALUE_API.md](VALUE_API.md), история проверок — в [журнале](../DEVELOPMENT_LOG.md#yahyo).

## Готово

| Часть | Где |
| --- | --- |
| `ZyValue`, заголовок `ZyObject`, равенство, хеш, истинность | [value.h](../include/zyron/value.h), [value.c](../src/runtime/value.c) |
| Точное сравнение `whole`, `real` и `octet` | [number.c](../src/runtime/number.c) |
| Арифметика, сравнения, биты, сдвиги | [operations.h](../include/zyron/operations.h), [operations.c](../src/runtime/operations.c) |
| Объект `text`, склейка, текст для `show` | [text.h](../include/zyron/text.h), [text.c](../src/runtime/text.c) |
| Преобразования `whole(value)`, `real(value)` | [conversion.h](../include/zyron/conversion.h), [conversion.c](../src/runtime/conversion.c) |
| Проверка аннотаций | [type.h](../include/zyron/type.h), [type.c](../src/runtime/type.c) |

## Не готово

| Часть | Чего ждёт |
| --- | --- |
| Сравнение, истинность и вывод коллекций, хеш `tuple` и `span`. Сейчас `ZY_VAL_UNSUPPORTED` | Слияния коллекций Firuz и их хранения в куче от Ibrohim |
| Проверка типов в анализаторе | Поля типа в AST и разбора аннотаций |
| Проверка типов и операции во время выполнения | VM |
| `vector[whole]` и другие параметры типов | Отдельного этапа |

## Как подключить

1. **Сначала PR 1 (память).** Без него модуль не собирается. Тестовый скрипт временно берёт память из `origin/feature/memory-gc`.
2. **Конфликт в `include/zyron/value.h`.** В `feature/functions-closures` лежит временная версия. При слиянии оставьте файл из `feature/value-object`.
3. **Свой объект в куче.** Если он попадает в `ZyValue`, первым полем поставьте `ZyObject` и заполните `kind`. Без этого функции модуля прочитают неверный вид объекта. Сейчас заголовка нет в `ZyCell` и `ZyClosure` (Behruz) и в `ZyManagedCollection` (Ibrohim).
4. **Ключи `map` и `set`.** Передайте в `ZyItemType` функции `zy_value_item_equal` и `zy_value_item_hash`.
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
- Тесты Behruz (closure, functions, suspend), Shohrux (async_frame) и Ibrohim (runtime_roots, collection_roots) проходят с новым `value.h`.

## Нужно от команды

- [ ] Zaynab: ревью и подтверждение пунктов «новое» в [VALUE_API.md](VALUE_API.md). Они уже реализованы так, как там описаны.
- [ ] Ibrohim: слияние PR 1, `ZyObject` в объектах коллекций.
- [ ] Behruz: `ZyObject` в `ZyCell` и `ZyClosure`, переход на `ZySourceSpan`.
- [ ] Umed: тип в присваивании и параметрах, переход на `ZySourceSpan`.
- [ ] Firuz: подтверждение правил равенства и хеша.
- [ ] Yusuf: инструкция проверки типа в VM.
- [ ] Ziyodullo: перевод `ZyValueStatus` в `fault`, `ZY_VAL_BAD_VALUE` — в `ValueError`.
