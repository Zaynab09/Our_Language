# Неявные преобразования типов — Ziyodullo / Yahyo

Источник: [VALUE_API.md, разделы 1 и 5, develop](https://github.com/Zaynab09/Our_Language/blob/develop/docs/VALUE_API.md),
[общий type.h](https://github.com/Zaynab09/Our_Language/blob/develop/include/zyron/type.h).
Правила этого контракта утверждены Zaynab 24.12.2026; это не новый набор правил.

## Аннотации, не арифметика

| Аннотация | Значение | Результат |
| --- | --- | --- |
| dynamic | Любое | Хранится без изменения |
| Любой конкретный тип | Тот же тип | Хранится без изменения |
| real | whole | Конверсия в real, округление разрешено |
| octet | Литерал whole 0–255 | Конверсия в octet |
| octet | Литерал whole вне диапазона | OverflowError |
| octet | Переменная whole, даже 0–255 | TypeError |
| whole | real, octet, logic, nil, text | TypeError |
| real | octet, logic, nil, text | TypeError |
| Остальные | Другой тип | TypeError |

IEEE 754 binary64 хранит целые точно до 2^53 включительно; после этого
некоторые целые округляются (например 9007199254740993 -> 9007199254740992.0).
Это **разрешённое** поведение для аннотации real, утверждённое в VALUE_API.
Правила арифметики и сравнения отличаются; они остаются в Value API.
Явные whole(value), real(value), text(value) реализуются Yahyo отдельно.

## Интеграция

- Встроенные типы, анализатор (Behruz): использовать общий
  `zy_type_check(annotation, known)` и `zy_type_coerce_literal` для литералов.
  Если возвращён RUNTIME, компилятор должен добавить шаг преобразования;
  при REJECT сообщить ошибку (для литерала учитывать результат именно literal API).
- VM (Yusuf): вызывать `zy_type_coerce` на каждом присваивании, передаче
  аргумента или возврате, если в соответствующем месте есть аннотация.
  Сохранять полученное значение, а не исходное. При ошибке использовать
  `zy_fault_from_value_status`; выходной слот при ошибке не меняется.
- Классы и метаклассы (Ziyodullo / Umed): для специфического класса
  сначала применяется проверка класса и ancestry через `zy_meta_type_match`.
  Базовое преобразование встроенных типов делегируется Yahyo через
  `zy_meta_type_coerce(kind, value, literal, out)` из `zyron/type_adapter.h`.
  Адаптер не проверяет принадлежность экземпляра конкретному классу.
- Значения локального ZyTypeKind и общего ZyType **не совпадают численно**.
  Вызвать `zy_meta_type_to_shared`, а не приводить enum через cast.
- Старые локальные `zy_type_name` и `zy_type_from_name` переименованы в
  `zy_meta_type_name` и `zy_meta_type_from_name`; локальные enum-константы
  и функции type_protocol также получили префикс META. Общие имена
  `ZY_TYPE_*` и `zy_type_*` принадлежат Yahyo.
- DEFERRED не означает автоматическое принятие. Проверка неизвестного
  значения и преобразование whole -> real выполняются до сохранения.

Не включать `tests/fixtures` в production include paths: там только тестовый
двойник общего контракта. При наличии реального type.h CMake компилирует
type_adapter.c в библиотеку. Для интеграционного CTest передать
ZYRON_TYPE_RUNTIME_LIBRARIES (реальная библиотека Value API со всеми
зависимостями) и ZYRON_VALUE_INCLUDE_DIR, если общий include не в корне.
По умолчанию 19 отдельных CTest-наборов, включая три набора типов.
25.12.2026 все три набора типов также прошли с настоящим Value API
(в снимке feature/classes `9416ed0`), без fixtures. Полный запуск
аннотированных программ в VM остаётся совместным этапом.
