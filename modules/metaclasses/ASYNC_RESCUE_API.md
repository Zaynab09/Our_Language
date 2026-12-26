# Async Rescue — контракт Ziyodullo / Shohrux / Yusuf / Behruz

Исходные зависимости: Shohrux [c722ad8](https://github.com/Zaynab09/Our_Language/commit/c722ad8bb7f2c4070a3e5feb8fe4ca4d6364b840),
Behruz [987f75c](https://github.com/Zaynab09/Our_Language/commit/987f75ce86a6ebcba6bea8f5940f7fd528c15776),
Value/GC из снимка Umed 9416ed0. Чужие исходники не изменены.

## API нашего модуля

Подключить `zyron/async_rescue.h`. Вызов `zy_async_rescue(vm, first, signal,
input, await_span, &fault, &diagnostic)` преобразует сигнал, ищет ближайший
handler только внутри текущей корутины и публикует исходный fault в GC-visible
стеке. `first` — индекс первого кадра корутины, не обязательно 0. IP уже после
ошибочной инструкции. В текущем прототипе Shohrux через suspension переносится
один кадр: first = calls->count - 1. Входное значение должно быть живым,
принадлежать тому же heap; активный стек трассируется VM.

| Сигнал | Реакция |
| --- | --- |
| ZY_START, ZY_VALUE | PASS — обычное выполнение |
| ZY_ERROR с живым публичным Fault | Сохранить тот же объект и исходный span |
| ZY_CANCEL | CancelledError с позицией await |
| ZY_INVALID_WAIT | TypeError с позицией await |
| ZY_CYCLE | RuntimeError с позицией await |
| ZY_BAD_STEP, ZY_ERROR с nil/не-Fault | INTERNAL — не перехватывать как языковую ошибку |

Правила для отмены, ошибочного await и цикла следуют текущему `async_fault.h`
Shohrux; `ZY_ERROR` обязан нести настоящий Fault, текст предварительно
преобразуется через `zy_fault_from_trigger` в точке возникновения ошибки.
Это исключает потерю первоначальной позиции и захват внутреннего nil.

| Результат | Действие VM |
| --- | --- |
| PASS | Обработать входной сигнал как обычно |
| HANDLED | Продолжить с новым IP; fault уже на стеке, не дублировать push |
| UNHANDLED | Вернуть `ZyValueStep {ZY_THROW, NULL, fault}` немедленно, чтобы scheduler закрепил объект |
| OOM | Передать diagnostic в аварийный путь без повторного выделения памяти |
| INTERNAL / BAD_ARGUMENT | Внутренняя диагностика, не публиковать перехватываемый fault |

При HANDLED выходное `fault` не меняется; при UNHANDLED стек и кадры не
меняются. При остальных ошибках также не изменяются стек и выходное
значение. Проверяются глубина обработчика, граница кадра и ёмкость стека
до перемещения IP. Сам вызов не запускает GC.

## Подключение Shohrux / Yusuf

В c722ad8 `async_frame.c:zy_execute_value` автоматически вызывает unwind
только для ZY_ERROR, а ZY_CANCEL/INVALID_WAIT/CYCLE передаёт callback. Тесты
показывают исправление прямого rescue именно для этих сигналов через
наш API в callback, без изменений планировщика. Для основного VM нужен
единый путь: передать *все* входные сигналы в VM dispatcher, вызвав
`zy_async_rescue` **до** старой ветки автоматического unwind; не выполнять
старый unwind повторно. Иначе внутренний `ZY_ERROR/nil` может быть ошибочно
перехвачен в старом прототипе, до нашей проверки.

Предложение Shohrux: готовый патч
[`patches/async-callback-rescue-opt-in.patch`](patches/async-callback-rescue-opt-in.patch)
сохраняет поведение старых callbacks по умолчанию и добавляет opt-in режим
`ZyValueTask.dispatch_errors_in_callback`. Новая VM задаёт true до
`zy_async_value`. Макрос `ZY_ASYNC_CALLBACK_RESCUE` обозначает поддержку.
Патч проверяется только на отдельной копии, не применяется к чужой ветке
без согласования. Yusuf вызывает наш API в typed callback, когда известна
позиция await. Пример маршрутизации (псевдокод, имена функций VM условны):

```c
ZyValue fault = zy_nil();
ZyError diagnostic;
ZyAsyncRescueStatus result = zy_async_rescue(vm, first, signal, input,
                                           await_span, &fault, &diagnostic);
switch (result) {
case ZY_ASYNC_RESCUE_HANDLED:
    signal = ZY_START; input = zy_nil();
    break; /* dispatch at handler IP */
case ZY_ASYNC_RESCUE_UNHANDLED:
    return (ZyValueStep){ZY_THROW, NULL, fault};
case ZY_ASYNC_RESCUE_PASS:
    break;
default:
    /* VM's own internal/OOM path, no recursive allocation */
    return vm_abort_with_diagnostic(diagnostic);
}
return vm_dispatch(vm, signal, input);
```

`ensure` — cleanup handler, создаваемый Compiler. При ошибке выбрать
ближайший handler через `zy_async_rescue`, сохранить полученный fault в
GC-visible слоте, выполнить ensure. После успешного ensure повторно передать
исходный fault с ZY_ERROR, а при ошибке ensure — новый fault. IP после cleanup
должен находиться за пределами его собственного защищённого диапазона, чтобы
не запустить ensure повторно. Для отложенного await внутри ensure pending
fault должен входить в приостановленный стек. Compiler также выполняет
ensure при обычном выходе, give, stop, skip; это не обязанность C API.

`zy_cancel` жёстко завершает задачу без возобновления; он не может исполнить
её ensure. Для отмены *самой исполняемой* корутины с cleanup нужен
`zy_task_interrupt`, либо согласованная кооперативная политика VM. Оба случая
доставляются как ZY_CANCEL, поэтому решение, можно ли поглотить собственную
отмену и какой terminal state выбрать, остаётся согласованию команды.
Отмена ожидаемой зависимости перехватывается как CancelledError; состояние
самой зависимости остаётся ZY_CANCELLED.

## Повторение тестов

```powershell
python -B modules/metaclasses/tests/run_native.py --werror
python -B modules/metaclasses/tests/run_integration.py --classes ../umed-classes --functions ../behruz-functions --async ../shohrux-async
python -B modules/metaclasses/tests/run_integration.py --classes ../umed-classes --functions ../behruz-functions --async ../shohrux-async --release
```

Девять новых C API сценариев с настоящим scheduler, GC, frames: прямой
cancel/rescue, исходный async fault, неверный await, цикл, неперехваченный
fault, ensure/rethrow, ensure/replacement, граница корутины и внутренний
сбой, OOM и непригодная глубина. Ensure в этих тестах исполняется реальными
callback и handler-таблицами, а не байткодом .zy. Дополнительно runner
проверяет четыре тестовые программы Shohrux: scheduler, frames, fault,
stress. В CMake передать `ZYRON_ASYNC_SOURCE_ROOT`,
`ZYRON_FUNCTIONS_SOURCE_ROOT`, `ZYRON_VALUE_INCLUDE_DIR` и
`ZYRON_TYPE_RUNTIME_LIBRARIES` для регистрации новых наборов.

На исходном снимке c722ad8: Debug и Release — 19/19 автономных,
22/22 реальных интеграционных (13 прежних + 9 новых), 4/4 тестовых программ
Shohrux. Итого 45/45 нативных запусков на режим. Статические тесты — 9/9.
Единственное предупреждение исходного Shohrux `async_frame.c` — отсутствующая
финальная новая строка (для неё отключён только -Werror, остальные предупреждения
по-прежнему приводят к ошибке). Сам CTest не запускался, его наборы вызваны напрямую.

На отдельной копии c722ad8 с предлагаемым opt-in патчем: 26/26 реальных
запусков в Debug и Release. Тест `async_error_identity` дополнительно
подтверждает доставку необработанного ZY_ERROR в единый dispatcher;
`async_boundary_internal` проверяет, что scheduler не переводит внутренний
nil в rescue. Все четыре старые тестовые программы Shohrux также проходят.
Патч устраняет предупреждение о финальной новой строке; применение проверено
через `git apply --check` к исходному снимку.

Полное сквозное выполнение .zy после подключения VM и parser остаётся
совместной приёмкой, не результатом этого тестирования.
