#ifndef BIA_ERRORS_H
#define BIA_ERRORS_H

typedef enum {
    BIA_OK = 0,
    BIA_ERR_NULL_POINTER      = -1,
    BIA_ERR_OUT_OF_MEMORY     = -2,
    BIA_ERR_INVALID_ARGUMENT  = -3,
    BIA_ERR_EMPTY_SCENARIO    = -4,
    BIA_ERR_INDEX_OUT_OF_BOUNDS = -5,
    BIA_ERR_IO_FAILURE        = -6,
    BIA_ERR_PARSE_FAILURE     = -7
} bia_status_t;

/* String estatica: nao deve ser liberada com free(). */
const char *bia_status_to_string(bia_status_t status);

#endif /* BIA_ERRORS_H */
