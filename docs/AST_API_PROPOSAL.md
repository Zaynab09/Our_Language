# ТЗ для Umed · Построение AST из Parser

**На согласование.** Автор запроса — Zaynab, владелец AST — Umed. Первый потребитель — Parser для `x = 10 + 20` и `show(x)`. Результат должен сохранять структуру, порядок операндов и позиции для Semantic Analyzer. Декларации ниже описывают предложение для C17.

## Типы и операции

Предполагается единый тип [ZySpan из предложения Token API](TOKEN_API_PROPOSAL.md). Parser передаёт ссылку на уже созданную арену согласно будущему контракту Ibrohim и Umed.

```c
#include <stddef.h>

typedef struct ZyAstArena ZyAstArena;
typedef struct ZyAstNode ZyAstNode;
typedef struct {
    const ZyAstNode *const *items;
    size_t count;
} ZyAstList;

typedef enum {
    ZY_AST_NAME, ZY_AST_LITERAL, ZY_AST_UNARY, ZY_AST_BINARY,
    ZY_AST_CALL, ZY_AST_ASSIGN, ZY_AST_EXPR_STMT, ZY_AST_BLOCK,
    ZY_AST_MODULE, ZY_AST_CYCLE, ZY_AST_FUNC, ZY_AST_EMIT,
    ZY_AST_STOP, ZY_AST_SKIP, ZY_AST_USE
} ZyAstKind;

typedef struct {
    ZyAstKind kind;
    ZySpan span;
    union {
        struct { ZySpan op; const ZyAstNode *operand; } unary;
        struct { ZySpan op; const ZyAstNode *left, *right; } binary;
        struct { const ZyAstNode *callee; ZyAstList args; } call;
        struct { const ZyAstNode *target, *value; } assign;
        struct { const ZyAstNode *expr; } single;
        ZyAstList children;
        struct { ZySpan name; const ZyAstNode *source, *body; } cycle;
        struct { ZySpan name; ZyAstList params; const ZyAstNode *body; } func;
        ZySpan module_name;
    } as;
} ZyAstSpec;

typedef enum { ZY_AST_OK, ZY_AST_OOM, ZY_AST_BAD_INPUT } ZyAstStatus;
ZyAstStatus zy_ast_make(ZyAstArena *arena, const ZyAstSpec *spec,
                        const ZyAstNode **out);
```

Parser оформляет узел через Tagged Union. Имя и литерал используют свой span. Для `stop` и `skip` достаточно вида и позиции. Выражение-инструкция и `emit` используют single, блок и модуль — children, `use` — module_name. Начальная форма `func` допускает список узлов имён параметров. Аннотации и прочие формы потребуют согласованного расширения. Span оператора сохраняет исходное написание. Для составного `not within` предлагается дополнительно согласовать нормализованный код операции, чтобы анализатору не приходилось повторять разбор текста.

## Пример из Pratt Parser

После чтения `10 + 20` оба дочерних узла уже построены. Parser собирает родителя, сохраняя порядок операндов:

```c
ZyAstSpec sum = {
    .kind = ZY_AST_BINARY,
    .span = expression_span,
    .as.binary = {.op = plus_span, .left = ten, .right = twenty}
};
const ZyAstNode *value = NULL;
ZyAstStatus status = zy_ast_make(arena, &sum, &value);
```

Только при OK Parser передаёт value как правую сторону ASSIGN. Аналогично аргументы `show(x)` передаются массивом в порядке исходника.

## Владение, отказы и приёмка

- Контекст компиляции владеет ареной до завершения анализа и генерации bytecode. Дочерние ссылки должны принадлежать той же арене и указывать на ранее созданные узлы. Parser не освобождает их по одному.
- `spec` и массивы ссылок Parser может хранить временно. При OK фабрика копирует поля и массивы ссылок в арену. Пустой список задаётся длиной 0 и допускает NULL. Исходник для всех span остаётся доступным по file_id.
- При корректном адресе out фабрика возвращает в него NULL при OOM или BAD_INPUT. Обязательная дочерняя ссылка, вид узла и границы span проверяются по согласованному контракту. Parser завершает построение при отказе фабрики. Частичный модуль не передаётся анализатору. Контекст целиком освобождает арену и при ошибке, и после успешной компиляции.
- Ожидаемые проверки владельца AST — порядок операндов и аргументов, пустой список, сохранность узла после освобождения временного массива, сохранение span и отказ выделения. Parser отдельно проверит дерево и восстановление после синтаксических ошибок.

**Ответ, который нужен от Umed.** Согласовать универсальную фабрику либо типизированные конструкторы, поля узлов MVP, тип оператора, время жизни исходника и API чтения дерева для Visitor и тестов. Формат внутреннего узла и управление ареной остаются за владельцами. [Сценарии Parser](PARSER_DESIGN.md)
