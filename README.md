# d_calc — Calculadora Dinâmica de Impacto de Desastres

Núcleo em C11 (`libbia`) para cálculo de BIA, SLE, ALE, ROI, comparação de cenários e curva de downtime, com interface gráfica local em GTK 3 e gráfico de curva em Cairo.

## Pré-requisitos

- `gcc` (ou `clang`), `make`, `pkg-config` e `valgrind`.
- GTK 3 de desenvolvimento: `libgtk-3-dev` (Debian/Ubuntu) ou `gtk3-devel` (Oracle Linux/RHEL).
- Servidor gráfico ativo (`DISPLAY`/Wayland) para abrir a janela.

## Comandos

```bash
make               # compila build/d_calc e build/libbia.a
make run           # compila e abre a janela
make test          # executa test_bia_engine e test_bia_io
make test-asan     # executa as suítes com ASan/UBSan + LeakSanitizer
make test-valgrind # executa binários limpos sob Valgrind
make test-mem      # executa test-asan e test-valgrind
make clean
```

## Estrutura do projeto

```text
d_calc/
├── include/            # Cabeçalhos públicos da libbia (tipos opacos, erros, engine, comparador, I/O, UI)
├── src/
│   ├── bia_errors.c    # Códigos de erro e bia_status_to_string()
│   ├── bia_scenario.c  # Struct opaca, array dinâmico 2x e bia_strdup()
│   ├── bia_engine.c    # Fórmulas BIA/SLE/ALE/ROI e curva de downtime (sem stdio.h)
│   ├── bia_comparator.c# Comparação pura com ponteiros emprestados (sem alocação interna)
│   ├── bia_io.c        # Importação/exportação CSV e JSON (locale-independente)
│   ├── bia_curve_chart.{h,c} # Gráfico Cairo da curva de downtime (exclusivo da UI)
│   ├── bia_ui.c        # Interface GTK 3 (HeaderBar, Stack, CSS nativo, cálculo reativo)
│   └── main.c          # Ponto de entrada (bia_ui_run)
├── tests/              # Suítes unitárias, testes golden da planilha e testes de I/O
├── Makefile            # Flags estritas C11; GTK/Cairo vinculados apenas ao binário d_calc
├── prd.md              # Requisitos funcionais e não funcionais
├── contract.md         # Contrato de arquitetura, memória e API
└── Calculadora Dinâmica de Impacto de Desastres (BIA, SLE e ALE).xlsx # Planilha de referência
```

## Interface

A janela usa `GtkHeaderBar` com ações globais de arquivo (**Carregar...**, **Salvar CSV**, **Salvar JSON**) e três visualizações no `GtkStack`, com CSS nativo compatível com temas claro e escuro do sistema:

* **Cenário:** abre preenchida com o cenário-base da planilha de referência (`SLE = R$ 37.820,00`, cobrindo as 4 categorias de impacto). Inclui parâmetros globais (RTO, RPO, ARO, gatilho de SLA e custo anual de DR), tabela editável de fatores de impacto (descrição, tipo, taxa unitária em `R$`, multiplicador e impacto calculado no SLE) e painel de resultados **reativo** (SLE, ALE, saldo anual, ROI em `%`, badge `VIÁVEL`/`REVISAR` e composição do SLE por categoria). Erros de validação aparecem inline na barra superior (`GtkInfoBar`) com destaque no campo, sem diálogos bloqueantes.
* **Comparação:** estado inicial explicativo quando vazia; **Adicionar cenário atual** clona o cenário em edição (`bia_scenario_clone`), evitando alterações retroativas, e **Remover selecionado** descarta um clone.
* **Curva de Downtime:** campo de passos em horas com presets rápidos (`24h`, `72h`, `7 dias`), gráfico desenhado em Cairo destacando a linha vertical tracejada do gatilho de SLA e tabela de pontos abaixo. Recalcula automaticamente ao abrir a aba; o impacto de RPO fica fora da curva.

A entrada numérica na interface aceita vírgula ou ponto decimal; a camada de arquivos sempre força `LC_NUMERIC=C`.

**Atalhos de teclado:** `Ctrl+O` (carregar), `Ctrl+S` (salvar JSON), `Ctrl+Shift+S` (salvar CSV), `Ctrl+Q` (fechar), `Delete` (remover item/comparação selecionado) e `Esc` (cancelar edição de célula).

## Testes e verificação de memória

- `test_bia_engine`: valida fórmulas, curva, comparador, ponteiros/erros, valores inválidos (`NaN`, `INFINITY`, negativos) e um teste *golden* comparando todos os números das 3 abas da planilha de referência.
- `test_bia_io`: valida round-trip CSV/JSON, escapes `\uXXXX`, rejeição de entradas malformadas (aspas abertas, colunas excedentes, linhas acima do limite) e independência de locale.
- `make test-mem` compila e executa dois binários separados por suíte porque ASan e Valgrind são incompatíveis no mesmo processo (ASan reserva *shadow memory* e o Valgrind aborta). Critério de aceite: zero erros nos sanitizers e `0 bytes in 0 blocks` / `0 errors from 0 contexts` no Valgrind.

## Como a conta funciona 

A calculadora responde a **quanto custa um desastre por ano esperado e se o investimento em Disaster Recovery (DR) se paga** em quatro passos:

### 1. **Estimar o custo de um único desastre (SLE — *Single Loss Expectancy*)**

Soma-se todos os fatores de impacto configurados para o cenário — o que depende do tempo fora do ar
- **RTO**, como vendas perdidas e equipe ociosa
- **RPO**, o que depende da janela de dados perdidos (como retrabalho de pedidos),
- **Multas contratuais de SLA**, disparadas se o RTO ultrapassar o contrato de SLA que você tem com seu cliente (gatilho)
- **Custos fixos de recuperação** (horas extras + infraestrutura temporária).

### 2. **Projetar a perda anual esperada (ALE — *Annualized Loss Expectancy*)**

Aqui multiplica-se o SLE pela frequência anual esperada do incidente (**ARO**).

Por exemplo, se um desastre custa `R$ 37.820` e ocorre em média 1 vez a cada 5 anos (`ARO = 0,2`), a perda anual esperada é `R$ 7.564/ano`.

Agora, se ele ocorre duas vezes por ano (`ARO = 2`), a perda anual esperada sobe para `R$ 75.640/ano`.

### 3. **Comparar com o custo anual de DR**

Calcula-se o **saldo anual** (`ALE − Custo DR`) e o **ROI (%)** sobre o investimento.

Se a perda anual esperada for maior ou igual ao custo da solução (`ALE ≥ Custo DR`), o investimento é **VIÁVEL**; caso contrário, aparece como **REVISAR**.

### 4. **Projetar a curva de downtime**

Varia apenas a duração da parada (`0,5h` até `24h`, por exemplo) mantendo os demais fatores, para visualizar como o prejuízo cresce hora a hora e o ponto em que você quebrou a SLA, acionando a multa.

O RPO fica fora da curva porque a perda de dados anterior ao incidente não depende de quanto tempo o sistema leva para voltar.

### Fórmulas

| Na interface | Tipo (API / arquivo) | Fórmula |
| --- | --- | --- |
| RTO linear (parada) | `RTO_LINEAR` | `unit_rate × multiplier × horas_de_parada` |
| RPO linear (dados) | `RPO_LINEAR` | `unit_rate × multiplier × rpo_hours` |
| Gatilho SLA (multa) | `SLA_TRIGGER` | `unit_rate × multiplier`, aplicado somente se `horas_de_parada > sla_trigger_hours` |
| Fixo (recuperação) | `FIXED_RECOVERY` | `unit_rate × multiplier` (valor fixo por incidente) |

- `RTO` = tempo de recuperação (horas)
- `RPO` = janela de dados perdidos (horas)
- `SLA_TRIGGER` = limite de tempo para recuperação antes da quebra de SLA (horas)
- `FIXED_RECOVERY` = custos fixos de recuperação (horas extras + infraestrutura temporária)
- `ARO` = frequência anual esperada do incidente (eventos/ano)

$$
\text{SLE} = \sum \text{Impacto}_{\text{RTO}} + \sum \text{Impacto}_{\text{RPO}} + \sum \text{Impacto}_{\text{SLA}} + \sum \text{Impacto}_{\text{Fixo}}
$$

$$
\text{ALE} = \text{SLE} \times \text{ARO}
$$

$$
\text{Saldo anual} = \text{ALE} - \text{Custo}_{\text{DR}}
$$

$$
\text{ROI (\%)} =
\begin{cases}
\dfrac{\text{ALE} - \text{Custo}_{\text{DR}}}{\text{Custo}_{\text{DR}}} \times 100 & \text{se } \text{Custo}_{\text{DR}} > 0 \\[8pt]
0 & \text{caso contrário}
\end{cases}
$$

$$
\text{Viabilidade} =
\begin{cases}
\text{VIÁVEL} & \text{se } \text{ALE} \ge \text{Custo}_{\text{DR}} \\
\text{REVISAR} & \text{se } \text{ALE} < \text{Custo}_{\text{DR}}
\end{cases}
$$

**Curva de downtime:** isola o impacto da parada para cada hora. $h \ge 0$ (excluindo $\text{RPO}$, pois a janela de dados perdidos antes de $t=0$ não depende da duração da parada):

$$
\text{Curva}(h) = \sum (\text{taxa}_i \cdot \text{mult}_i \cdot h)_{\text{RTO}} + \mathbb{I}(h > \text{gatilho}_{\text{SLA}})\sum (\text{taxa}_j \cdot \text{mult}_j)_{\text{SLA}} + \mathbb{I}(h > 0)\sum (\text{taxa}_k \cdot \text{mult}_k)_{\text{Fixo}}
$$

onde $\mathbb{I}(\cdot)$ vale $1$ quando a condição é verdadeira e $0$ caso contrário; o campo `sla_triggered` indica se $h > \text{gatilho}_{\text{SLA}}$.

## Formatos de arquivo

CSV (seção de parâmetros, cabeçalho dos itens, itens; linhas iniciadas por `#` são ignoradas na importação; validação estrita de aspas, número de colunas e tamanho de linha):

```csv
"Cenário Base",2,4,0.2,1,30000
description,type,unit_rate,multiplier
"Receita / Vendas perdidas",RTO_LINEAR,15000,0.6
"Produtividade ociosa",RTO_LINEAR,60,25
"Perda e retrabalho de dados",RPO_LINEAR,35,80
"Multas / SLA contratual",SLA_TRIGGER,2500,1
"Horas extras de engenharia",FIXED_RECOVERY,120,16
"Infraestrutura temporária",FIXED_RECOVERY,1200,1
```

JSON simples (suporta escapes padrão e `\uXXXX` BMP; o campo `result` é opcional e ignorado na importação):

```json
{
  "name": "Cenário Base",
  "params": {
    "rto_hours": 2,
    "rpo_hours": 4,
    "aro_rate": 0.2,
    "sla_trigger_hours": 1,
    "dr_annual_cost": 30000
  },
  "items": [
    { "description": "Receita / Vendas perdidas", "type": "RTO_LINEAR", "unit_rate": 15000, "multiplier": 0.6 },
    { "description": "Produtividade ociosa", "type": "RTO_LINEAR", "unit_rate": 60, "multiplier": 25 },
    { "description": "Perda e retrabalho de dados", "type": "RPO_LINEAR", "unit_rate": 35, "multiplier": 80 },
    { "description": "Multas / SLA contratual", "type": "SLA_TRIGGER", "unit_rate": 2500, "multiplier": 1 },
    { "description": "Horas extras de engenharia", "type": "FIXED_RECOVERY", "unit_rate": 120, "multiplier": 16 },
    { "description": "Infraestrutura temporária", "type": "FIXED_RECOVERY", "unit_rate": 1200, "multiplier": 1 }
  ]
}
```

Tipos aceitos: `RTO_LINEAR`, `RPO_LINEAR`, `SLA_TRIGGER`, `FIXED_RECOVERY` (com ou sem o prefixo `BIA_IMPACT_`). A leitura/escrita numérica força `LC_NUMERIC=C`, protegendo os arquivos contra locales que usam vírgula decimal.

## Notas de implementação

- Nenhuma função do núcleo usa `stdio.h`, chama `exit`/`abort` ou faz I/O; erros são propagados por `bia_status_t`.
- GTK 3 e Cairo (`bia_ui.c` e `bia_curve_chart.c`) são vinculados apenas ao alvo `build/d_calc`; `libbia.a` e os testes não dependem de interface gráfica.
- `bia_strdup` é um helper interno porque `strdup` não faz parte de C11 pedântico.
- Parâmetros e fatores são validados com `isfinite(val) && val >= 0.0` (rejeita `NaN` e `INFINITY`).
- `bia_compare` recebe ponteiros emprestados e não aloca; a UI clona cada cenário com `bia_scenario_clone` antes de adicioná-lo à tabela comparativa e destrói todos os clones ao encerrar.
