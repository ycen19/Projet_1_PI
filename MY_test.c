/*
 * MY_test.c — автономные тесты программы управления бытовым кондиционером
 *
 * Практическая работа по дисциплине «Программная инженерия», ТУСУР
 * Автор: Едмель Крист, гр. 025
 * Выполнено с помощью ИИ-ассистента Claude (Anthropic)
 * Проверяются требования ТЗ (ГОСТ 19.201-78), таблицы 4.1 и 4.2.
 *
 * Макрос TEST_BUILD исключает функцию main() из файла main.c,
 * что позволяет подключить проверяемый код напрямую.
 *
 * Сборка:  gcc -Wall -o MY_test MY_test.c
 * Запуск:  ./MY_test
 */

#define TEST_BUILD
#include "main.c"

static int tests_total  = 0;
static int tests_failed = 0;

/* Проверка одного условия */
static void check(int condition, const char *name)
{
    tests_total++;
    if (condition) {
        printf("  [ OK   ] %s\n", name);
    } else {
        printf("  [ ОШИБ ] %s\n", name);
        tests_failed++;
    }
}

/* ---------- Тест 1. Диапазон уставки температуры ---------- */

static void test_setpoint_range(void)
{
    Puk p;
    puk_init(&p);

    printf("\nТест 1 — диапазон уставки температуры (ТЗ, таблица 4.1)\n");

    check(puk_set_temp(&p, 16) == 0 && p.setpoint == 16,
          "нижняя граница +16 °C принимается");
    check(puk_set_temp(&p, 30) == 0 && p.setpoint == 30,
          "верхняя граница +30 °C принимается");
    check(puk_set_temp(&p, 22) == 0 && p.setpoint == 22,
          "значение внутри диапазона принимается");

    check(puk_set_temp(&p, 15) == -1 && p.setpoint == 22,
          "значение +15 °C отвергается, уставка не изменена");
    check(puk_set_temp(&p, 31) == -1 && p.setpoint == 22,
          "значение +31 °C отвергается, уставка не изменена");
}

/* ---------- Тест 2. Защита компрессора ---------- */

static void test_compressor_protection(void)
{
    Puk p;
    puk_init(&p);
    puk_set_mode(&p, MODE_COOL);
    puk_set_temp(&p, 22);

    printf("\nТест 2 — защита компрессора: пауза 3 мин (ТЗ, таблица 4.1)\n");

    puk_step(&p, 25.0f, 1);          /* жарко — компрессор пускается */
    check(p.compressor == 1, "компрессор пускается при превышении уставки");

    puk_step(&p, 20.0f, 1);          /* холодно — компрессор остановлен */
    check(p.compressor == 0, "компрессор останавливается при достижении уставки");

    puk_step(&p, 25.0f, 1);          /* снова жарко, но прошло менее 3 мин */
    check(p.compressor == 0, "повторный пуск раньше 3 мин заблокирован");

    p.time_s += COMP_LOCK_SEC;       /* выдержка 3 мин */
    puk_step(&p, 25.0f, 1);
    check(p.compressor == 1, "повторный пуск через 3 мин разрешён");
}

/* ---------- Тест 3. Аварийные ситуации ---------- */

static void test_alarms(void)
{
    Puk p;

    printf("\nТест 3 — аварийные ситуации (ТЗ, таблицы 4.1 и 4.2)\n");

    /* Отказ датчика температуры */
    puk_init(&p);
    puk_set_mode(&p, MODE_COOL);
    puk_set_temp(&p, 22);
    puk_step(&p, 25.0f, 1);
    check(p.compressor == 1, "исходно компрессор работает");

    puk_step(&p, 25.0f, 0);          /* датчик отказал */
    check(p.error == ERR_SENSOR,  "отказ датчика: выставлен код ошибки 1");
    check(p.compressor == 0,      "отказ датчика: компрессор заблокирован");
    check(p.fan_running == 0,     "отказ датчика: вентилятор остановлен");

    /* Перегрев */
    puk_init(&p);
    puk_set_mode(&p, MODE_COOL);
    puk_step(&p, (float)T_OVERHEAT, 1);
    check(p.error == ERR_OVERHEAT, "перегрев: выставлен код ошибки 2");
    check(p.compressor == 0,       "перегрев: компрессор заблокирован");

    /* Возврат в норму после восстановления датчика */
    puk_init(&p);
    puk_set_mode(&p, MODE_COOL);
    puk_set_temp(&p, 22);
    puk_step(&p, 25.0f, 0);
    puk_step(&p, 25.0f, 1);
    check(p.error == ERR_NONE, "после восстановления датчика ошибка снята");
}

/* ---------- Тест 4. Режимы работы ---------- */

static void test_modes(void)
{
    Puk p;

    printf("\nТест 4 — режимы работы (ТЗ, таблица 4.1)\n");

    /* Вентиляция: компрессор не используется */
    puk_init(&p);
    puk_set_mode(&p, MODE_FAN);
    puk_set_temp(&p, 22);
    puk_step(&p, 28.0f, 1);
    check(p.compressor == 0 && p.fan_running == 1,
          "вентиляция: работает только вентилятор");

    /* Обогрев: компрессор пускается при низкой температуре */
    puk_init(&p);
    puk_set_mode(&p, MODE_HEAT);
    puk_set_temp(&p, 24);
    puk_step(&p, 20.0f, 1);
    check(p.compressor == 1, "обогрев: компрессор пускается ниже уставки");

    /* Автоматический режим выбирает охлаждение */
    puk_init(&p);
    puk_set_mode(&p, MODE_AUTO);
    puk_set_temp(&p, 22);
    puk_step(&p, 28.0f, 1);
    check(p.compressor == 1, "авторежим: при превышении уставки включается охлаждение");

    /* Автоматический режим в зоне нечувствительности */
    puk_init(&p);
    puk_set_mode(&p, MODE_AUTO);
    puk_set_temp(&p, 22);
    puk_step(&p, 22.0f, 1);
    check(p.compressor == 0, "авторежим: в пределах уставки компрессор не пускается");
}

/* ---------- Тест 5. Точность поддержания температуры ---------- */

static void test_accuracy(void)
{
    Puk   p;
    float room_t = 22.0f;
    float t_min  = 1000.0f;
    float t_max  = -1000.0f;
    long  i;

    printf("\nТест 5 — точность поддержания температуры ±1 °C (ТЗ, таблица 4.1)\n");

    puk_init(&p);
    puk_set_mode(&p, MODE_COOL);
    puk_set_temp(&p, 22);

    /* Один час работы в установившемся режиме */
    for (i = 0; i < 60 * 60; i++) {
        puk_step(&p, room_t, 1);
        room_t = room_model(room_t, p.compressor);

        if (room_t < t_min) t_min = room_t;
        if (room_t > t_max) t_max = room_t;
    }

    printf("  диапазон температуры за час: от %.1f до %.1f °C\n", t_min, t_max);
    check(t_min >= 21.0f && t_max <= 23.0f,
          "температура удерживается в пределах 22 ±1 °C");
}

/* ---------- Точка входа ---------- */

int main(void)
{
    printf("Тестирование программы управления бытовым кондиционером\n");
    printf("========================================================\n");

    test_setpoint_range();
    test_compressor_protection();
    test_alarms();
    test_modes();
    test_accuracy();

    printf("\n========================================================\n");
    printf("Всего проверок: %d, пройдено: %d, не пройдено: %d\n",
           tests_total, tests_total - tests_failed, tests_failed);

    if (tests_failed == 0) {
        printf("Результат: все проверки пройдены.\n");
        return 0;
    }
    printf("Результат: обнаружены несоответствия требованиям ТЗ.\n");
    return 1;
}
