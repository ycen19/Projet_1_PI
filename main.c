/*
 * main.c — Программа управления бытовым кондиционером (ПУК)
 *
 * Практическая работа по дисциплине «Программная инженерия», ТУСУР
 * Автор: Едмель Крист, гр. 025
 * Выполнено с помощью ИИ-ассистента Claude (Anthropic)
 * Реализация по ТЗ (ГОСТ 19.201-78), раздел 4.1.
 *
 * Файл содержит управляющую логику и имитационную модель помещения,
 * позволяющую проверить работу программы без реального оборудования.
 *
 * Сборка:  gcc -Wall -o main main.c
 * Запуск:  ./main
 */

#include <stdio.h>

/* ---------- Константы по ТЗ, таблица 4.1 ---------- */

#define T_MIN            16    /* минимальная уставка, °C            */
#define T_MAX            30    /* максимальная уставка, °C           */
#define COMP_LOCK_SEC   180    /* защита компрессора: 3 мин          */
#define T_OVERHEAT       55    /* порог перегрева, °C                */

/*
 * Зона нечувствительности регулятора. ТЗ требует точности ±1 °C,
 * поэтому порог переключения взят вдвое меньше допуска: при зоне,
 * равной самому допуску, компрессор переключался бы только на его
 * границе, запаса бы не оставалось, и температура выходила бы за допуск.
 */
#define T_DEADBAND     0.5f

/* Режимы работы */
typedef enum {
    MODE_COOL = 0,   /* охлаждение   */
    MODE_HEAT,       /* обогрев      */
    MODE_FAN,        /* вентиляция   */
    MODE_DRY,        /* осушение     */
    MODE_AUTO        /* автоматический */
} Mode;

/* Скорость вентилятора */
typedef enum {
    FAN_1 = 1,
    FAN_2,
    FAN_3,
    FAN_AUTO
} FanSpeed;

/* Коды ошибок */
typedef enum {
    ERR_NONE = 0,
    ERR_SENSOR = 1,      /* отказ датчика температуры */
    ERR_OVERHEAT = 2     /* перегрев                  */
} ErrCode;

/* Состояние программы */
typedef struct {
    int      setpoint;        /* уставка температуры, °C          */
    Mode     mode;            /* текущий режим                    */
    FanSpeed fan;             /* заданная скорость вентилятора    */
    int      power_on;        /* 1 — кондиционер включён          */

    int      compressor;      /* 1 — компрессор работает          */
    int      fan_running;     /* 1 — вентилятор работает          */
    ErrCode  error;           /* код аварии                       */

    long     time_s;          /* системное время, с               */
    long     comp_stop_time;  /* момент последней остановки, с    */
} Puk;

/* ---------- Инициализация ---------- */

void puk_init(Puk *p)
{
    p->setpoint       = 24;
    p->mode           = MODE_COOL;
    p->fan            = FAN_AUTO;
    p->power_on       = 1;
    p->compressor     = 0;
    p->fan_running    = 0;
    p->error          = ERR_NONE;
    p->time_s         = 0;
    p->comp_stop_time = -COMP_LOCK_SEC;  /* первый пуск без задержки */
}

/* ---------- Команды пульта ---------- */

/* Установка уставки. Возвращает 0 при успехе, -1 при выходе за диапазон. */
int puk_set_temp(Puk *p, int t)
{
    if (t < T_MIN || t > T_MAX)
        return -1;
    p->setpoint = t;
    return 0;
}

void puk_set_mode(Puk *p, Mode m)
{
    p->mode = m;
}

void puk_set_fan(Puk *p, FanSpeed f)
{
    p->fan = f;
}

/* ---------- Защита компрессора (ТЗ, таблица 4.1) ---------- */

/* Повторный пуск разрешён не ранее чем через COMP_LOCK_SEC после остановки. */
int compressor_may_start(const Puk *p)
{
    return (p->time_s - p->comp_stop_time) >= COMP_LOCK_SEC;
}

static void compressor_set(Puk *p, int on)
{
    if (on && !p->compressor) {
        if (compressor_may_start(p))
            p->compressor = 1;
    } else if (!on && p->compressor) {
        p->compressor     = 0;
        p->comp_stop_time = p->time_s;
    }
}

/* ---------- Один цикл управления (1 с) ---------- */

/*
 * room_t    — показание датчика, °C
 * sensor_ok — 0 означает отказ датчика
 */
void puk_step(Puk *p, float room_t, int sensor_ok)
{
    Mode m;

    p->time_s++;

    /* Аварийные ситуации: блокировка компрессора и вентилятора */
    if (!sensor_ok) {
        p->error = ERR_SENSOR;
        compressor_set(p, 0);
        p->fan_running = 0;
        return;
    }
    if (room_t >= T_OVERHEAT) {
        p->error = ERR_OVERHEAT;
        compressor_set(p, 0);
        p->fan_running = 0;
        return;
    }
    p->error = ERR_NONE;

    if (!p->power_on) {
        compressor_set(p, 0);
        p->fan_running = 0;
        return;
    }

    /* Автоматический режим выбирает охлаждение или обогрев */
    m = p->mode;
    if (m == MODE_AUTO) {
        if (room_t > p->setpoint + T_DEADBAND)
            m = MODE_COOL;
        else if (room_t < p->setpoint - T_DEADBAND)
            m = MODE_HEAT;
        else
            m = MODE_FAN;
    }

    switch (m) {
    case MODE_COOL:
    case MODE_DRY:
        if (room_t > p->setpoint + T_DEADBAND)
            compressor_set(p, 1);
        else if (room_t <= p->setpoint - T_DEADBAND)
            compressor_set(p, 0);
        p->fan_running = 1;
        break;

    case MODE_HEAT:
        if (room_t < p->setpoint - T_DEADBAND)
            compressor_set(p, 1);
        else if (room_t >= p->setpoint + T_DEADBAND)
            compressor_set(p, 0);
        p->fan_running = 1;
        break;

    case MODE_FAN:
    default:
        compressor_set(p, 0);
        p->fan_running = 1;
        break;
    }
}

/* ---------- Имитационная модель помещения ---------- */

/*
 * Упрощённая тепловая модель: при работе компрессора воздух охлаждается,
 * при остановке температура возвращается к наружной.
 */
#define T_OUTSIDE   32.0f    /* наружная температура, °C      */
#define K_COOL     0.010f    /* охлаждение, °C/с (0,6 °C/мин) */
#define K_DRIFT   0.0003f    /* естественный нагрев, °C/с     */

float room_model(float room_t, int compressor_on)
{
    if (compressor_on)
        room_t -= K_COOL;
    else
        room_t += (T_OUTSIDE - room_t) * K_DRIFT;
    return room_t;
}

/* ---------- Вывод на дисплей и имитация работы ----------
 *
 * Функции ниже нужны только самостоятельной программе. При сборке
 * тестов (MY_test.c) макрос TEST_BUILD исключает их вместе с main().
 */

#ifndef TEST_BUILD

static const char *mode_name(Mode m)
{
    switch (m) {
    case MODE_COOL: return "охлаждение";
    case MODE_HEAT: return "обогрев";
    case MODE_FAN:  return "вентиляция";
    case MODE_DRY:  return "осушение";
    default:        return "авто";
    }
}

/*
 * Вывод строки, дополненной пробелами до заданной ширины.
 * Ширина считается в символах, а не в байтах: в кодировке UTF-8
 * кириллическая буква занимает два байта, поэтому формат "%-10s"
 * выравнивает такие строки неверно.
 */
static void print_pad(const char *s, int width)
{
    const unsigned char *q = (const unsigned char *)s;
    int n = 0;

    fputs(s, stdout);
    while (*q) {
        if ((*q & 0xC0) != 0x80)   /* начальный байт символа */
            n++;
        q++;
    }
    while (n++ < width)
        putchar(' ');
}

/* Вывод строки состояния — имитация дисплея внутреннего блока */
static void display(const Puk *p, float room_t)
{
    printf("%4ld:%02ld | %5.1f | %2d | ",
           p->time_s / 60, p->time_s % 60, room_t, p->setpoint);
    print_pad(mode_name(p->mode), 10);
    fputs(" | ", stdout);
    print_pad(p->compressor ? "РАБОТАЕТ" : "стоп", 10);
    fputs(" | ", stdout);
    print_pad(p->error ? "ОШИБКА" : "норма", 6);
    putchar('\n');
}

int main(void)
{
    Puk   p;
    float room_t = 29.0f;
    int   sensor_ok = 1;
    long  i;

    puk_init(&p);
    puk_set_mode(&p, MODE_COOL);
    puk_set_temp(&p, 22);

    printf("Программа управления бытовым кондиционером\n");
    printf("Режим: %s, уставка: %d °C, начальная температура: %.1f °C\n\n",
           mode_name(p.mode), p.setpoint, room_t);
    printf("мин:с  | T,°C  | SP | режим      | компрессор | состояние\n");
    printf("-------+-------+----+------------+------------+----------\n");

    /* 40 минут работы, вывод каждые 2 минуты */
    for (i = 0; i < 40 * 60; i++) {

        /* на 30-й минуте имитируется отказ датчика температуры */
        if (i == 30 * 60) {
            sensor_ok = 0;
            printf("\n--- имитация отказа датчика температуры ---\n\n");
        }

        puk_step(&p, room_t, sensor_ok);
        room_t = room_model(room_t, p.compressor);

        if (p.time_s % 120 == 0)
            display(&p, room_t);
    }

    printf("\nИмитация завершена. Код ошибки: %d\n", p.error);
    return 0;
}

#endif /* TEST_BUILD */
