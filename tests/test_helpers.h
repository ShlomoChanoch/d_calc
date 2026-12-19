#ifndef TEST_HELPERS_H
#define TEST_HELPERS_H

#include <math.h>
#include <stdio.h>

static int bia_tests_run = 0;
static int bia_tests_failed = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++bia_tests_run;                                                        \
        if (!(condition)) {                                                     \
            fprintf(stderr, "FALHA %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            ++bia_tests_failed;                                                 \
        }                                                                       \
    } while (0)

static int bia_approx(double actual, double expected)
{
    double difference = fabs(actual - expected);
    double scale = fabs(actual) > fabs(expected) ? fabs(actual) : fabs(expected);
    return difference <= 1e-9 * (1.0 + scale);
}

#define TEST_REPORT(name)                                                       \
    do {                                                                        \
        printf("%s: %d verificacoes, %d falhas\n",                               \
               name, bia_tests_run, bia_tests_failed);                          \
    } while (0)

#endif /* TEST_HELPERS_H */
