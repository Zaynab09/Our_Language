# Fault API — передача ошибок в attempt/rescue

Владелец: Ziyodullo (feature/metaclasses). Контракт для Behruz, Umed, Yusuf,
Yahyo и Ibrohim. Реализация объекта проверена с настоящими Value, GC и
zy_call_unwind; сквозное выполнение исходных программ в VM пока не подтверждено.

## Источники

- [Behruz: FUNCTIONS_API.md (контракт обработки ошибок)](https://github.com/Zaynab09/Our_Language/blob/02d157c8ba8d9e09020b2c158ba0ba1b0352d354/docs/FUNCTIONS_API.md)
- [Behruz: frame.h (zy_call_unwind)](https://github.com/Zaynab09/Our_Language/blob/b6b5729881586fc2a79004480d786af72efb96a9/include/zyron/frame.h)
- [Yahyo: VALUE_API.md](https://github.com/Zaynab09/Our_Language/blob/a025641b323f95cdca3fba5da73979317a3ddc6c/docs/VALUE_API.md)
- [Yahyo: value.h (ZyValue/ZyObjectKind)](https://github.com/Zaynab09/Our_Language/blob/7130bef3165f4b4519ae9db78cd4d45a8a410aed/include/zyron/value.h)

## Что предоставляем

Подключить `zyron/fault.h`. Используется общий ZyValue с тегом
ZY_VALUE_OBJECT и видом ZY_OBJ_FAULT; новый тег не вводится.
ZyFault владеет копией ZyError и строкой сообщения, не содержит ссылок
на другие GC-объекты. Текст сообщения доступен как пара message/message_length
(включая встроенные NUL); diagnostic.message — ограниченное представление
для диагностики. zy_error_fault_name возвращает имя категории.

| Функция | Назначение |
| --- | --- |
| zy_fault_new(heap, error, out) | Создать fault из публичной ошибки |
| zy_fault_from_value_status(heap, status, span, out, diagnostic) | Перевести статус Value API и создать fault; сохранить диагностику даже при OOM |
| zy_fault_from_trigger(heap, operand, span, out) | Передать тот же fault без выделения памяти; для текста создать RuntimeError (предложение для согласования) |
| zy_fault_view(value) | Получить заимствованный const ZyFault* или NULL |

Все функции создания пишут в out только при ZY_FAULT_OK.
NO_ERROR означает успех исходной операции, NOT_PUBLIC — внутреннюю ошибку
(например, неподдерживаемую операцию Value API), BAD_ARGUMENT — нарушение
контракта вызова, BAD_OPERAND — недопустимый аргумент trigger, OOM — отказ
выделения памяти. Для BAD_OPERAND VM должен сообщить TypeError по правилам
языка, если это будет согласовано. При OOM использовать сохранённую
диагностику/аварийный путь, не пытаться рекурсивно выделять исключение.
Публичное имя MemoryError доступно даже при отказе выделения самого fault.

## Подключение в VM

1. После ошибочной операции Value API вызвать zy_fault_from_value_status;
   передать разрешённые координаты ZyDiagnosticSpan, не сырой ZySourceSpan.
2. Для trigger существующего fault использовать его же значение;
   исходная диагностика и идентичность сохраняются. Для текстового операнда
   категория RuntimeError пока предлагается, не считать её утверждённой.
3. До снятия значения со стека или вызова потенциально собирающего GC кода
   закрепить объект через действующий GC root/retain. Новый fault не rooted;
   zy_heap_alloc по контракту сам сборку не вызывает.
4. VM оставляет IP после неудачной инструкции, резервирует место для fault
   и вызывает Behruz-ов `zy_call_unwind(&calls, first, &stack_top)`.
   При true кладёт тот же fault в stack[stack_top++] (корень стека VM должен
   его видеть) и только затем снимает временный корень. При false кадры
   сохранены для stack trace: выводит диагностику и завершает обработку
   ошибки; для корутины first ограничивает её собственные кадры.
5. Не менять стек вызовов вручную в модуле fault. Handler-таблицы,
   скрытые временные слоты и выполнение блоков относятся к Compiler/VM.

## Правила bare rescue из контракта Behruz

- Поддерживаемый MVP — обычный rescue, без фильтра типов или привязки имени.
- Handler выбирается из самого внутреннего подходящего защищённого диапазона.
- ensure выполняется на обычном выходе, give, stop, skip и при ошибке;
  компилятор отвечает за развёртывание cleanup на этих путях.
- Исключение внутри ensure заменяет предыдущее. give/stop/skip внутри
  ensure запрещены по согласованным правилам Behruz.
- После исключительного ensure срабатывает trigger с сохранённым fault:
  API сохраняет его исходную идентичность. Отдельный bare rethrow, typed rescue,
  имя ошибки и правила обработки отмены задачи — следующий этап, ещё не утверждены.

## Проверки

Три самостоятельных набора CTest: fault_create, fault_trigger, fault_value.
Они используют только тестовые реализации Value/Heap/Text и проверяют ошибки,
владение строкой, UTF-8, NUL, повторный trigger, сохранение out, OOM и все
статусы Value API. Это не проверка настоящего GC.

Для интеграции подключить реальные заголовки Value API через
ZYRON_VALUE_INCLUDE_DIR, а при финальной линковке — реализации heap и text.
После слияния нужны сквозные проверки: корневая защита при GC, вложенный rescue,
ошибка из вызванной функции, ensure на всех путях выхода, замена ошибки в ensure,
неперехваченная ошибка с сохранёнными кадрами и границы корутин.

25.12.2026: `real_value_faults`, `real_trigger_unwind`, `real_oom`,
`real_hook_fault_rollback` успешно
прошли с реальными Value, GC и frame.c Behruz (`987f75c`). Проверены ошибки
реальных операций, сохранение Fault при GC, передача того же объекта между
обработчиками, граница корутины, неперехваченная ошибка, отказ аллокатора
и передача исходного fault из after_create при откате класса.
Это проверка C API, не исполнение attempt/rescue/ensure на языке ZYRON.
Команда и зависимости — в [INTEGRATION_TESTS.md](INTEGRATION_TESTS.md).

Для асинхронных ошибок подключить `zyron/async_rescue.h`:
см. [ASYNC_RESCUE_API.md](ASYNC_RESCUE_API.md). Мост нормализует сигналы
задач, сохраняет идентичность Fault и выполняет переход к обработчику
в пределах корутины, не повторяя unwind.
