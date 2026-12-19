# d_calc — Calculadora Dinâmica de Impacto de Desastres

Núcleo em C11 (`libbia`) para cálculo de BIA, SLE, ALE, ROI, comparação de cenários e curva de downtime, com interface gráfica local em GTK 3.

## Pré-requisitos

- `gcc` (ou `clang`), `make`, `pkg-config` e `valgrind`.
- GTK 3 de desenvolvimento: `libgtk-3-dev` (Debian/Ubuntu) ou `gtk3-devel` (Oracle Linux/RHEL).
- Servidor gráfico ativo (`DISPLAY`/Wayland) para abrir a janela.

## Comandos

```bash
make            # compila build/d_calc e build/libbia.a
make run        # compila e abre a janela
make test       # executa test_bia_engine e test_bia_io
make test-mem   # ASan/UBSan em um binário; Valgrind em outro binário limpo
make clean
```

## Interface

A janela usa `GtkHeaderBar` com ações de arquivo (**Carregar...**, **Salvar CSV**, **Salvar JSON**) e três visualizações no `GtkStack`:

* **Cenário:** parâmetros globais (RTO, RPO, ARO, gatilho de SLA e custo anual de DR), tabela editável de fatores de impacto (descrição, tipo, taxa unitária em `R$`, multiplicador e impacto calculado no SLE) e painel de resultados em tempo real (SLE, ALE, saldo anual, ROI em `%`, badge `VIÁVEL`/`REVISAR` e composição do SLE por categoria). Erros de validação aparecem inline na barra superior, sem diálogos bloqueantes.
* **Comparação:** estado inicial explicativo quando vazia; **Adicionar cenário atual** clona o cenário em edição (`bia_scenario_clone`), evitando alterações retroativas, e **Remover selecionado** descarta um clone.
* **Curva de Downtime:** campo de passos em horas com presets rápidos (`24h`, `72h`, `7 dias`), gráfico desenhado em Cairo destacando o gatilho de SLA e tabela de pontos abaixo. O impacto de RPO fica fora da curva.

A entrada numérica na interface aceita vírgula ou ponto decimal; a camada de arquivos sempre força `LC_NUMERIC=C`. Atalhos: `Ctrl+O` (carregar), `Ctrl+S` (salvar JSON), `Ctrl+Shift+S` (salvar CSV) e `Ctrl+Q` (fechar).

`make test-mem` usa dois binários por suíte porque ASan e Valgrind não podem coexistir: o ASan reserva *shadow memory* e o Valgrind aborta. Critério de aceite: zero erros nos sanitizers e `0 bytes in 0 blocks` / `0 errors from 0 contexts` no Valgrind.

## Regras de cálculo

| Tipo | Fórmula |
| --- | --- |
| `RTO_LINEAR` | `unit_rate × multiplier × horas_de_parada` |
| `RPO_LINEAR` | `unit_rate × multiplier × rpo_hours` |
| `SLA_TRIGGER` | valor aplicado somente se `horas_de_parada > sla_trigger_hours` |
| `FIXED_RECOVERY` | valor fixo por incidente |

- `SLE` = soma dos quatro impactos; `ALE = SLE × ARO`; `saldo = ALE − custo_anual_DR`.
- `ROI = (saldo / custo_anual_DR) × 100` quando o custo é maior que zero; caso contrário, `0`.
- `VIAVEL` se `ALE ≥ custo_anual_DR`; `REVISAR` caso contrário.

**Curva de downtime:** isola o impacto da parada. Em cada passo `h`, usa `RTO_LINEAR` com `h`, aplica `SLA_TRIGGER` se `h > gatilho` e inclui `FIXED_RECOVERY` uma vez quando `h > 0`. `RPO_LINEAR` fica fora da curva: o RPO é a janela de dados perdidos **antes** de `t=0` e não depende da duração da parada. O campo `sla_triggered` indica se o limite de horas foi cruzado (`h > gatilho`).

## Formatos de arquivo

CSV (seção de parâmetros, cabeçalho dos itens, itens; linhas iniciadas por `#` são ignoradas na importação):

```csv
"Base",4,2,0.25,1,10000
description,type,unit_rate,multiplier
"Receita perdida",RTO_LINEAR,1000,0.5
"Multa contratual",SLA_TRIGGER,5000,1
```

JSON simples (o campo `result` é opcional e ignorado na importação):

```json
{
  "name": "Base",
  "params": {
    "rto_hours": 4,
    "rpo_hours": 2,
    "aro_rate": 0.25,
    "sla_trigger_hours": 1,
    "dr_annual_cost": 10000
  },
  "items": [
    { "description": "Receita perdida", "type": "RTO_LINEAR", "unit_rate": 1000, "multiplier": 0.5 }
  ]
}
```

Tipos aceitos: `RTO_LINEAR`, `RPO_LINEAR`, `SLA_TRIGGER`, `FIXED_RECOVERY` (com ou sem o prefixo `BIA_IMPACT_`). A leitura/escrita numérica força `LC_NUMERIC=C`, protegendo os arquivos contra locales que usam vírgula decimal.

## Notas de implementação

- Nenhuma função do núcleo usa `stdio.h`, chama `exit`/`abort` ou faz I/O; erros são propagados por `bia_status_t`.
- `bia_strdup` é um helper interno porque `strdup` não faz parte de C11 pedântico.
- Parâmetros e fatores são validados com `isfinite(val) && val >= 0.0` (rejeita `NaN` e `INFINITY`).
- `bia_compare` recebe ponteiros emprestados e não aloca; a UI clona cada cenário com `bia_scenario_clone` antes de adicioná-lo à tabela comparativa.
