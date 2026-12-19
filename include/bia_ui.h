#ifndef BIA_UI_H
#define BIA_UI_H

/* Entrada da aplicacao GTK 3. Inicializa a interface, roda o loop de eventos
   e retorna 0 ao encerrar. A biblioteca (libbia) nao depende de GTK. */
int bia_ui_run(int argc, char **argv);

#endif /* BIA_UI_H */
