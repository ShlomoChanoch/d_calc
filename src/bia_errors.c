#include "bia_errors.h"

const char *bia_status_to_string(bia_status_t status)
{
    switch (status) {
    case BIA_OK:
        return "ok";
    case BIA_ERR_NULL_POINTER:
        return "ponteiro obrigatório passado como NULL";
    case BIA_ERR_OUT_OF_MEMORY:
        return "falha de alocação de memória";
    case BIA_ERR_INVALID_ARGUMENT:
        return "argumento inválido";
    case BIA_ERR_EMPTY_SCENARIO:
        return "cenário sem itens de impacto";
    case BIA_ERR_INDEX_OUT_OF_BOUNDS:
        return "índice fora dos limites";
    case BIA_ERR_IO_FAILURE:
        return "falha de leitura/escrita de arquivo";
    case BIA_ERR_PARSE_FAILURE:
        return "formato inválido ao importar dados";
    default:
        return "código de erro desconhecido";
    }
}
