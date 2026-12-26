# Совместная нативная проверка и передача в VM

25.12.2026. Снимки веток GitHub, без изменения чужих исходников:

| Ветка | Коммит | Использовано |
| --- | --- | --- |
| feature/classes | [9416ed0](https://github.com/Zaynab09/Our_Language/commit/9416ed0c8039b3286377d530bd9994f1d732f177) | classes.c, новый API метакласса, реальные Value/Collections/GC из этой ветки |
| feature/functions-closures | [987f75c](https://github.com/Zaynab09/Our_Language/commit/987f75ce86a6ebcba6bea8f5940f7fd528c15776) | frame.h, frame.c |
| feature/execution | [af271c0](https://github.com/Zaynab09/Our_Language/commit/af271c0eb39d2599ea2ba8b5667c3b057ef50ad9) | просмотр текущих VM и таблицы ошибок, не линковалась в тесты |

## Повторение проверок без Docker

Из корня нашей ветки, указывая отдельные checkout или распакованные ZIP:

```powershell
python -B modules/metaclasses/tests/run_native.py --werror
python -B modules/metaclasses/tests/run_integration.py --classes ../umed-classes --functions ../behruz-functions
python -B modules/metaclasses/tests/run_integration.py --classes ../umed-classes --functions ../behruz-functions --release
```

Скрипт не меняет чужие файлы и не добавляет их в Git. Компилирует C17
из реальных исходников, без `tests/fixtures`, с `-Wall -Wextra -Wpedantic -Werror`.
На Windows поддержан установленный Windhawk Clang 20.1.3.

| Проверка | Debug | Release |
| --- | --- | --- |
| Автономные наборы | 19/19 | 19/19 |
| Реальные классы и GC | 6/6 | 6/6 |
| Реальные типы и преобразования | 3/3 | 3/3 |
| Реальные Fault, Value, GC, классы и Call Frames | 4/4 | 4/4 |
| Всего нативных запусков на режим | 32/32 | 32/32 |

Статические проверки Python — 8/8. CTest как программа не запускался;
нативные скрипты вызвали тестовые исполняемые программы напрямую.
Три новых сценария `real_value_faults`, `real_trigger_unwind`, `real_oom`
также доступны в опциональном CMake-режиме с `ZYRON_VALUE_INCLUDE_DIR`,
`ZYRON_TYPE_RUNTIME_LIBRARIES` и `ZYRON_FUNCTIONS_SOURCE_ROOT`.
Четвёртый сценарий `real_hook_fault_rollback` доступен также при передаче
`ZYRON_UMED_RUNTIME_LIBRARIES`: объединяет реальную фабрику, исключение из
after_create, откат и сборку класса, передачу исходного объекта в handler
и снятие всех временных GC-корней.

Дополнение: [ASYNC_RESCUE_API.md](ASYNC_RESCUE_API.md) описывает девять
новых real async rescue проверок и четыре регрессионных тестовых программы
Shohrux. При передаче `--async` в run_integration.py всего 26 реальных
запусков (22 наших + 4 Shohrux), вместе с автономными — 45/45 на режим;
статические тесты — 9/9. Без `--async` прежние 13 проверок сохраняются.

## Handoff Yusuf и Behruz

1. VM включает `zyron/umed_adapter.h` и использует `zy_meta_class_create`.
   Передаёт base, явный meta (если был), members, span; inherited_metaclass=NULL.
   Адаптер сам читает метакласс base, проверяет совместимость до хуков и
   сохраняет выбранный метакласс через GC-трассируемый API Umed. VM разрешает
   языковые хуки в синхронные callbacks и публикует успешный класс до release.
2. В `src/vm/vm.c` Yusuf функция value_error сейчас формирует текст через
   `zy_exec_value_message`; общего fault/unwind в проверенном снимке ещё нет.
   Вызвать `zy_fault_from_value_status` и `zy_fault_from_trigger` при реализации
   обработки ошибок; использовать `zy_error_from_value_status` для диагностики
   без аллокации. `ZY_VAL_UNSUPPORTED` и неизвестный статус — внутренние ошибки,
   не превращать их в перехватываемый RuntimeError.
3. Behruz уже предоставляет `zy_call_unwind`. Сохранить Fault GC-корнем,
   зарезервировать слот, вызвать `zy_call_unwind`, опубликовать тот же объект
   при успехе, затем снять корень. При false сохранить кадры для stack trace.
   Из hook передаётся исходное исключение, а не созданная заново копия.
4. Compiler/VM отвечают за handler-таблицы, скрытые слоты, выполнение ensure
   на всех путях выхода и фактическое выполнение языковых callbacks. Наш модуль
   не реализует VM или AST. Категория текстового trigger (RuntimeError)
   остаётся предложенным правилом, до подтверждения Team Lead.

## Сквозная приёмка после подключения VM

| Сценарий | Ожидаемый результат |
| --- | --- |
| Обычный blueprint и meta=Meta | Хуки синхронны, класс публикуется после after_create |
| Наследование без явного meta | Используется метакласс родителя |
| Явный тот же метакласс или потомок | Успешное создание |
| Несовместимый метакласс | MetaclassError до любого хука, класс не опубликован |
| Ошибка after_create | Неопубликованный класс освобождается GC; исходный fault перехватывается |
| Деление на ноль внутри вызванной функции | Ближайший rescue, исходный ZeroDivisionError |
| Вложенные rescue и ensure, повторный trigger | Тот же fault, правильный порядок cleanup |
| Ошибка внутри ensure | Новый fault заменяет предыдущий |
| Ошибка без handler | Диагностика и сохранённые кадры |
| whole → real, whole-литерал → octet | Разрешённые преобразования; выход за диапазон → OverflowError |

Это критерии будущих сквозных тестов, не результаты выполнения исходных
программ. Отдельное согласование и ревью PR остаются обязательными.
