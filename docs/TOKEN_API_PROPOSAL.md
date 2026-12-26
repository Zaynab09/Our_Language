# ТЗ для Firuz · Token API для Parser

**На согласование.** Автор запроса — Zaynab, владелец Lexer — Firuz. Цель первого шага — разобрать присваивание, вызов и блок цикла и указать место ошибки. Ниже эскиз C17. После обсуждения Firuz определяет окончательный публичный заголовок Lexer.

## Данные и операции

```c
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t file_id;
    size_t begin, end;
} ZySpan;

typedef enum {
    ZY_T_NAME, ZY_T_NUMBER, ZY_T_TEXT, ZY_T_RUNE, ZY_T_KEYWORD,
    ZY_T_OPERATOR, ZY_T_DELIMITER, ZY_T_NEWLINE, ZY_T_INDENT,
    ZY_T_DEDENT, ZY_T_EOF, ZY_T_INVALID
} ZyTokenKind;

typedef struct {
    ZyTokenKind kind;
    ZySpan span;
} ZyToken;

typedef struct {
    const char *bytes;
    size_t length;
    uint32_t file_id;
} ZySource;

typedef struct ZyTokenStream ZyTokenStream;
typedef enum { ZY_LEX_READY, ZY_LEX_BAD_ARGUMENT, ZY_LEX_OOM } ZyLexStatus;
ZyLexStatus zy_tokens_open(ZySource source, ZyTokenStream **out);
ZyToken zy_tokens_peek(const ZyTokenStream *stream, size_t ahead);
ZyToken zy_tokens_advance(ZyTokenStream *stream);
void zy_tokens_close(ZyTokenStream *stream);
```

Предлагается предварительная токенизация. После успешного открытия просмотр и продвижение больше не выделяют память. Lexer владеет буфером токенов, Parser получает токен по значению. Вызывающий код владеет исходными байтами и держит их доступными вплоть до окончания работы всех потребителей span, включая диагностику AST. Для `ZySpan` предлагается одно общее определение с Umed. Диапазон байтов полуоткрытый, длина лексемы равна `end - begin`. Для ключевого слова, оператора или разделителя Parser определяет точное написание по байтам диапазона. Копирование строки и завершающий ноль не требуются.

## Взаимодействие и ошибки

- На входе `out` указывает на доступный слот. При отказе открытия слот получает NULL. Пустой исходник допустим. После успеха Parser передаёт живой stream в операции и один раз вызывает close. Ошибки выделения останавливают разбор.
- При неизвестной лексеме Lexer выдаёт INVALID с диапазоном ошибки и продвигается. Предлагаемый минимальный вариант — одна диагностика Parser «недопустимая лексема» на этот токен. Если Firuz предусматривает собственную подробную диагностику, согласовать передачу причины и единственного владельца сообщения.
- `peek(stream, 0)` читает текущий токен, `peek(stream, 1)` — следующий. Просмотр за концом и повторный advance на EOF дают тот же EOF. Вложенность считает Lexer. После последней значимой строки ожидаются NEWLINE, все оставшиеся DEDENT и EOF. EOF и синтетические токены в конце файла имеют пустой span на конце буфера. Пустые и комментарные строки сами не открывают блок.

Пример операции Parser после разбора левого операнда. Здесь `at_word` — локальное сравнение категории и байтов токена с ожидаемым ключевым словом.

```c
if (at_word(source, zy_tokens_peek(stream, 0), "not") &&
    at_word(source, zy_tokens_peek(stream, 1), "within")) {
    zy_tokens_advance(stream);
    zy_tokens_advance(stream);
    /* Pratt Parser читает правый операнд операции not within. */
}
```

**Ответ, который нужен от Firuz.** Подтвердить модель буфера или предложить ленивый вариант с явной ошибкой чтения. Согласовать кодирование точного оператора, span синтетических токенов, обработку комментариев и переносов внутри скобок. Критерии приёмки — стабильный EOF, неизменная позиция после peek, два DEDENT при закрытии двух блоков и локализация ошибочной лексемы. [Сценарии Parser](PARSER_DESIGN.md)
