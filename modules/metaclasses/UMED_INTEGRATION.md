# Интеграция метаклассов с классами Umed

Ветка Umed: [feature/classes](https://github.com/Zaynab09/Our_Language/tree/feature/classes).
Проверенный контракт: [classes.h](https://github.com/Zaynab09/Our_Language/blob/6a8236c70b1f2cb748d226544785f83cedfe73ef/prototypes/classes/classes.h),
[classes.c](https://github.com/Zaynab09/Our_Language/blob/6a8236c70b1f2cb748d226544785f83cedfe73ef/prototypes/classes/classes.c).
GC: [gc.h](https://github.com/Zaynab09/Our_Language/blob/feature/classes/include/memory/gc.h).
Обновлённый контракт хранения метакласса: [425ab9a](https://github.com/Zaynab09/Our_Language/commit/425ab9acd43fe9e252c04d7bd24fb1cec4643ab1), проверен на снимке feature/classes `9416ed0`. Нативная совместная сборка с реальными классами и GC успешно проверена.

## Граница ответственности

- Umed владеет ZyClass/ZyInstance, атрибутами, MRO, дескрипторами, методами
  и GC-трассировкой классов. Используется его реальный classes.h; не дублируем
  структуры или поиск атрибутов, не меняем файлы Umed.
- Ziyodullo владеет фабрикой, хуками, адаптером и обработкой ошибок.
- Compiler/VM разрешает значение из meta=Meta и преобразует языковые методы
  в синхронные callbacks. Yusuf согласился с 13 предложениями и уточнил:
  совместим тот же метакласс или его потомок; иначе MetaclassError до хуков.
  Адаптер реализует эту проверку по MRO. Когда meta= отсутствует, выбирается
  метакласс, читаемый из base через `zy_class_metaclass`. Umed реализовал
  GC-трассируемую ссылку и `zy_class_set_metaclass`; адаптер сохраняет
  выбранный метакласс до after_create. Поле inherited_metaclass оставлено
  как необязательная проверка согласованности прежнего контракта, обычно NULL.
  Имена и привязка языковых методов к callbacks остаются работой VM.

## API (zyron/umed_adapter.h)

| Функция | Назначение |
| --- | --- |
| zy_meta_class_create | Создаёт обычный или метакласс-управляемый класс через Umed |
| zy_meta_class_release | Снимает ровно одну внешнюю GC-ссылку результата |
| zy_meta_class_view | Возвращает заимствованный ZyClass из живого ZyValue с ZY_OBJ_CLASS |
| zy_meta_class_compatible | Проверяет наследование по MRO Umed для type protocol |
| zy_meta_class_status_error | Переводит все ZyClassStatus в ZyError по таблице Yusuf |

Спецификация ZyMetaClassSpec передаёт имя, один необязательный base, массив
ZyMetaMember (имя и настоящий ZyMember Umed), необязательный явный метакласс (metaclass), метакласс родителя
(inherited_metaclass, необязательная проверка, обычно NULL), исходную позицию. Один прямой базовый класс — действующее ограничение нашего
v0.1; C3 Umed уже поддерживает несколько баз, но адаптер это не открывает.

## Порядок создания и GC

1. Проверить имя/массив, закрепить base и прочитать его метакласс через getter; закрепить явный и унаследованный метаклассы и object-значения
   всех членов через zy_gc_retain. Внешний код обязан передать живые handles
   из одной кучи и неизменяемые данные на время вызова.
2. Выбрать явный метакласс или унаследованный. Если указаны оба, явный
   обязан совпадать с унаследованным или быть его потомком по MRO.
   Иначе MetaclassError до resolver и хуков. Если выбран метакласс,
   вызвать VM resolver ZyMetaResolveFn, который возвращает синхронные хуки.
   Если resolver не предоставлен или отклонил метакласс — MetaclassError.
3. before_create получает ZyClassDeclaration; namespace_data указывает на
   заимствованный ZyMetaNamespace с массивом членов и count.
4. Вызвать zy_class_new, удержать создаваемый класс до любых последующих
   действий. Вызвать `zy_class_set_metaclass` для выбранного метакласса.
   Передать каждый член в zy_class_define в исходном порядке
   (замена одноимённого члена по контракту Umed).
5. after_create получает живой класс с установленными членами; может
   добавить/изменить атрибуты через API Umed. Хуки не могут публиковать или
   удерживать provisional class; побочные эффекты за пределами класса
   не откатываются.
6. На успехе выходной ZyClass* владеет ровно одной внешней GC-ссылкой.
   VM публикует в отслеживаемом GC слоте `zy_class_value(out)` и вызывает
   `zy_meta_class_release(heap, out)`. При любой ошибке выход NULL;
   освобождаются все временные ссылки, сборщик мусора освобождает
   недостижимый объект и частично построенное пространство имён.

## Вызов из VM (согласование Yusuf)

Включить `zyron/umed_adapter.h`. Вызвать **zy_meta_class_create** (не
низкоуровневую zy_class_factory_create):

    ZyClass *created = NULL;
    ZyError diagnostic;
    bool ok = zy_meta_class_create(heap, &spec, resolve_meta, vm,
                                   &created, &diagnostic);

При ok VM сохраняет zy_class_value(created) в GC-visible слот и затем
вызывает zy_meta_class_release(heap, created). Метакласс уже сохранён
адаптером через class API Umed; отдельный setter из VM больше не требуется.
VM также не должна самостоятельно вычислять inherited_metaclass: передать NULL.

При !ok created == NULL. Если пользовательский hook вызвал исходный fault,
VM должен сохранить этот ZyValue в своём GC-rooted pending exception
(например, в контексте resolver), вернуть false и при необходимости
передать его диагностику в ZyError. После возврата VM передаёт **тот же**
fault в Attempt/Rescue; не заменять его новым. Если исходного fault нет,
VM создаёт его из diagnostic через zy_fault_new. При OOM использовать
аварийную диагностику без рекурсивного выделения.

## Ошибки классов

`zy_meta_class_status_error(status, span, error)` возвращает ZyErrorCode,
не выделяя память, и сохраняет позицию для ошибок. По таблице Yusuf:

| Статус | Ошибка |
| --- | --- |
| ZY_CLASS_OK | Нет ошибки |
| ZY_CLASS_BAD_INPUT, ZY_CLASS_DUPLICATE_BASE, ZY_CLASS_INCONSISTENT_MRO | TypeError |
| ZY_CLASS_OOM | MemoryError |
| ZY_CLASS_NO_ATTRIBUTE, ZY_CLASS_READ_ONLY | AttributeError |
| ZY_CLASS_NOT_CALLABLE, ZY_CLASS_BAD_ARITY | TypeError |
| Неизвестный статус | Внутренняя ошибка |

Необработанная ошибка resolver/hook -> MetaclassError; при наличии
исходной диагностики она сохраняется. Согласование Umed и Team Lead
ещё требуется. Сам Umed-ов модуль не изменялся.

## Проверки и подключение

По умолчанию шесть тестов umed_plain, umed_hooks, umed_rollback, umed_foreign,
umed_metaclass_compatibility, umed_status
используют только тестовые двойники класса и GC-refcount. Не являются
проверкой настоящей кучи. Проверяют порядок callbacks, наследование, установку
членов, передачу владения, rollback, отказ выделения, чужую кучу,
наследование и конфликт метаклассов до хуков, всю таблицу статусов.

В отдельном checkout feature/classes можно выполнить настоящую интеграцию
без слияния чужого кода в нашу ветку. Пример из корня нашей ветки (PowerShell,
Umed checkout в соседней папке umed-classes):

    $u = (Resolve-Path ../umed-classes).Path
    cmake -S modules/metaclasses -B modules/metaclasses/build-umed "-DZYRON_VALUE_INCLUDE_DIR=$u/include" "-DZYRON_UMED_CLASS_INCLUDE_DIR=$u/prototypes/classes" "-DZYRON_UMED_SOURCE_ROOT=$u"
    cmake --build modules/metaclasses/build-umed --config Debug
    ctest --test-dir modules/metaclasses/build-umed -C Debug -R umed --output-on-failure

Опциональный metaclasses.umed_real_integration компилирует реальные classes.c
и src/memory/*.c из checkout, проверяет сборку мусора внутри callbacks,
сохранение графа и освобождение после rollback. В общей сборке вместо исходников
можно передать ZYRON_UMED_RUNTIME_LIBRARIES (цели классов и памяти).

25.12.2026: 6/6 тестов прошли с настоящими classes.c/GC на Windows x64
(Clang C17, -Werror). Проверены GC внутри callbacks, автоматическое наследование,
хранение метакласса до after_create и после GC, конфликт до хуков и rollback.
Для полноценного запуска blueprint/meta=Meta остаётся подключение Parser/Compiler/VM
и языковой resolver. См. [INTEGRATION_TESTS.md](INTEGRATION_TESTS.md).
