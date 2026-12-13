#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "parser.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <signal.h>

#define MAX_JOBS 64 // Número máximo de trabajos simultáneos en la lista
#define LIBRE   0   // Hueco disponible en la lista de trabajos
#define RUNNING 1   // Trabajo ejecutándose en segundo plano (&)
#define STOPPED 2   // Trabajo detenido temporalmente con Ctrl+Z (SIGTSTP)

typedef struct {
    int id;             // Número de trabajo mostrado al usuario ([1], [2]...)
    pid_t *pids;        // Array dinámico con los PIDs de los procesos de la línea
    int ncommands;      // Número total de mandatos enlazados en la tubería
    int vivos;          // Contador de procesos de este trabajo que aún no han terminado
    int estado;         // Estado actual del trabajo (LIBRE, RUNNING o STOPPED)
    char comando[1024]; // Texto del mandato original introducido por el usuario
} Trabajo;

Trabajo lista_jobs[MAX_JOBS]; // Tabla global que almacena todos los trabajos activos o parados


    pid_t *pids_fg = NULL;
    int num_fg = 0;

    
    int obtener_max_id(void) { //Funcion para encontrar el trabajo mas alto
        int i; //Indice para recorrer toda la lista de trabajos
        int max_id; //Guardara el id mas alto que encontremos activo

        max_id = 0;
        for (i = 0; i < MAX_JOBS; i++) { //Recorremos los 64 huecos de la lista
         if (lista_jobs[i].estado != LIBRE && lista_jobs[i].id > max_id) { //Si esta ocupado y su id es mayor
            max_id = lista_jobs[i].id; //Actualizamos max_id
         }
        }

        return max_id; //Devolvemos el id mas alto (o 0 si no hay ninguno)
    }

    //MANDATOS INTERNOS
    void cd (tline *linea, int i) {
        char *ruta;  //Puntero donde guardaremos la direccion de memoria de la ruta
        char actual[1024]; //Char para almacenar la nueva ruta

        if(linea->commands[i].argc == 1) { //Si el numero de comandos es 1, solo cd
            ruta = getenv("HOME"); //Guardamos en ruta el valor de la variable HOME
            if(ruta == NULL) { //Si home es nulo ERROR
                fprintf(stderr, "cd: Variable HOME no definida\n");
                return;
            }
        }
        else if(linea->commands[i].argc == 2) { //Si el usuario nos introduce una ruta destino, la asignamos a la variable ruta
            ruta = linea->commands[i].argv[1];
        }
        else { //Si hay demasiados argumentos, mostramos error y salimos
            fprintf(stderr, "cd: Demasiados argumentos\n"); 
            return;
        }

        if(chdir(ruta) != 0) { //Ejecutamos chdir, si chdir tuvo exito entonces devuelve 0, sino error
            fprintf(stderr, "cd: %s: %s\n", ruta, strerror(errno));
            return;
        }

        if(getcwd(actual, sizeof(actual)) != NULL) { //Recogemos la ruta actual y la imprimimos por salida estandar
            fprintf(stdout, "%s\n", actual);
        }

    }


    void mi_umask(tline *linea, int i) {
        mode_t actual;
        long valor;
        char *endptr;

        if (linea->commands[i].argc == 1) {
            actual = umask(0);
            umask(actual);
            fprintf(stdout, "%04o\n", actual);
        }
        else if (linea->commands[i].argc == 2) {
            errno = 0;
            valor = strtol(linea->commands[i].argv[1], &endptr, 8);
            if (errno != 0 || *endptr != '\0' || linea->commands[i].argv[1][0] == '\0' || valor < 0 || valor > 0777) {
                fprintf(stderr, "umask: %s: valor octal inválido\n", linea->commands[i].argv[1]);
                return;
            }
        umask((mode_t)valor);
        }
        else {
            fprintf(stderr, "umask: Demasiados argumentos\n");
        }
    }

    void jobs(void) {
        int i; //Indice para recorrer toda la lista de trabajos
        int max_id; //Guardara el id mas alto activo para saber cual lleva el signo '+'
        char signo; //Sera '+' para el trabajo mas reciente y '-' para el resto

        max_id = obtener_max_id();

        //Recorremos la lista e imprimimos solo los trabajos que estan corriendo o parados
        for (i = 0; i < MAX_JOBS; i++) { //Volvemos a recorrer toda la lista
            if (lista_jobs[i].estado != LIBRE) { //Filtramos para saltarnos los huecos libres
                if (lista_jobs[i].id == max_id) { //Si es el trabajo mas reciente lleva '+'
                signo = '+';
            } else { //Si es un trabajo anterior lleva '-'
                signo = '-';
            }

            if (lista_jobs[i].estado == RUNNING) { //Si se lanzo con & o se reanudo con bg
                fprintf(stdout, "[%d]%c Running                 %s\n", lista_jobs[i].id, signo, lista_jobs[i].comando);
            } else if (lista_jobs[i].estado == STOPPED) { //Si se quedo pausado con Ctrl+Z
                fprintf(stdout, "[%d]%c Stopped                 %s\n", lista_jobs[i].id, signo, lista_jobs[i].comando);
                }
            }
        }
    }




    void bg(tline *linea, int pos) {
        int i, j;
        int idx = -1; // Índice en lista_jobs del trabajo elegido
        int id_buscado;
        int max_stopped_id;
        char *arg;

        if (linea->commands[pos].argc == 1) {
            // Caso 1: "bg" sin argumentos -> buscamos el trabajo STOPPED con mayor id
            max_stopped_id = 0;
            for (i = 0; i < MAX_JOBS; i++) {
                if (lista_jobs[i].estado == STOPPED && lista_jobs[i].id > max_stopped_id) {
                    max_stopped_id = lista_jobs[i].id;
                    idx = i;
                }
            }
            if (idx == -1) {
                fprintf(stderr, "bg: no hay ningún trabajo parado\n");
                return;
            }
        } 
        else if (linea->commands[pos].argc == 2) {
            // Caso 2: "bg N" o "bg %N" -> buscamos el trabajo con ese id
            arg = linea->commands[pos].argv[1];
            if (arg[0] == '%') {
                arg++; // Saltamos el '%' si lo escribió
            }
            id_buscado = atoi(arg);

            for (i = 0; i < MAX_JOBS; i++) {
                if (lista_jobs[i].estado != LIBRE && lista_jobs[i].id == id_buscado) {
                    idx = i;
                    break;
                }   
            }

            if (idx == -1) {
                fprintf(stderr, "bg: %s: no existe ese trabajo\n", linea->commands[pos].argv[1]);
                return;
            }
            if (lista_jobs[idx].estado != STOPPED) {
                fprintf(stderr, "bg: el trabajo [%d] ya está en ejecución\n", lista_jobs[idx].id);
                return;
            }
        } 
        else {
            fprintf(stderr, "bg: Demasiados argumentos\n");
            return;
        }

    // Reanudamos todos los procesos de ese trabajo (por si era una tubería)
    for (j = 0; j < lista_jobs[idx].ncommands; j++) {
        kill(lista_jobs[idx].pids[j], SIGCONT);
    }

    // Actualizamos su estado a RUNNING y lo mostramos
    lista_jobs[idx].estado = RUNNING;
    fprintf(stdout, "[%d]+ %s &\n", lista_jobs[idx].id, lista_jobs[idx].comando);
    }





// Manejador de SIGINT (Ctrl+C) en el padre
void manejador_sigint(int sig) {
    (void)sig; //Para que no salte warning de parametro sin usar
    printf("\n");
    // Si NO hay comandos corriendo en primer plano, pintamos un prompt nuevo
    if (num_fg == 0) {
        printf("msh> ");
        fflush(stdout);
    }
}

// Manejador de SIGTSTP (Ctrl+Z) en el padre
void manejador_sigtstp(int sig) {
    int i;
    (void)sig; //Para que no salte warning de parametro sin usar
    printf("\n");
    if (num_fg > 0 && pids_fg != NULL) {
        // Si hay procesos en foreground, los paramos uno a uno
        for (i = 0; i < num_fg; i++) {
            kill(pids_fg[i], SIGSTOP);
        }
    } else {
        printf("msh> ");
        fflush(stdout);
    }
}



void registrar_job(pid_t *pids, int ncommands, char *linea_original, int estado) {
    int i;
    int max_id;

    max_id = obtener_max_id();

    
    for (i = 0; i < MAX_JOBS; i++) {   //Buscamos el primer hueco LIBRE y guardamos los datos del trabajo
        if (lista_jobs[i].estado == LIBRE) {
            lista_jobs[i].id = max_id + 1;
            lista_jobs[i].pids = pids;
            lista_jobs[i].ncommands = ncommands;
            lista_jobs[i].vivos = ncommands;
            lista_jobs[i].estado = estado;

            // Copiamos el texto del mandato y borramos el '\n' del Enter final
            strncpy(lista_jobs[i].comando, linea_original, sizeof(lista_jobs[i].comando) - 1);
            lista_jobs[i].comando[sizeof(lista_jobs[i].comando) - 1] = '\0';
            lista_jobs[i].comando[strcspn(lista_jobs[i].comando, "\n")] = '\0';

            //Imprimimos por pantalla según cómo haya entrado
            if (estado == RUNNING) {
                printf("[%d] %d\n", lista_jobs[i].id, pids[ncommands - 1]);
            } else if (estado == STOPPED) {
                printf("[%d]+ Stopped                 %s\n", lista_jobs[i].id, lista_jobs[i].comando);
            }
            return;
        }
    }

    fprintf(stderr, "Error: límite de trabajos alcanzado\n");
    free(pids);
}


void actualizar_job(pid_t pid) { //Funcion para quitar un trabajo en segundo plano y actualizar el struct TRABAJOS
    int i; //Indice para recorrer los trabajos de la lista
    int j; //Indice para recorrer los PIDs dentro de cada trabajo(Por si tenemso mas de un mandato(tuberias))

    for (i = 0; i < MAX_JOBS; i++) { //Recorremos toda la lista de trabajos
        if (lista_jobs[i].estado != LIBRE) { //Si el hueco esta ocupado, miramos dentro
            for (j = 0; j < lista_jobs[i].ncommands; j++) { //Recorremos todos los PIDs de los mandatos de ese trabajo
                if (lista_jobs[i].pids[j] == pid) { //Si el PID coincide con el proceso que acaba de terminar
                    lista_jobs[i].vivos--; //Restamos 1 al contador de procesos vivos de este trabajo

                    if (lista_jobs[i].vivos == 0) { //Si ya han terminado todos los procesos de este trabajo, lo quitamos
                        free(lista_jobs[i].pids); //Liberamos la memoria del array de PIDs
                        lista_jobs[i].pids = NULL; //Dejamos el puntero a NULL por seguridad
                        lista_jobs[i].estado = LIBRE; //Marcamos el hueco como LIBRE para poder reutilizarlo
                    }
                    return; //Salimos de la funcion porque ya hemos actualizado el trabajo
                }
            }
        }
    }
}



    int main (void) {
        char buffer[1024]; //Buffer donde almacenamos lo que nos llega por entrada estandar y que le pasamos a tokenize
        pid_t pid; //Proceso para crear hijo
        tline *linea; //Variable de tipo puntero a linea que usamos para apuntar a la funcion tokenize()
        int i;
        int parado;
        int status;
        int fd_redir;
        int fd[2];
        int fd_entrada = -1;
        pid_t *pids;
        pid_t pid_term; //Variable donde guardamos el PID del hijo en segundo plano que acaba de morir

        signal(SIGQUIT, SIG_IGN);
        signal(SIGINT, manejador_sigint);
        signal(SIGTSTP, manejador_sigtstp);

        while(1) {
            while ((pid_term = waitpid(-1, NULL, WNOHANG)) > 0) { //Comprobamos sin bloquear si algun hijo en segundo plano ha terminado
                actualizar_job(pid_term); //Si ha terminado alguno, lo actualizamos en la lista y limpiamos el zombi
            }

            fprintf(stdout, "msh> "); //Imprimimos el prompt "msh>"
            fflush(stdout); //Ignoramos linea vacia y vovlemos a mostrar el prompt

            if(fgets(buffer, 1024, stdin) == NULL) { //Si no nos llega nada por entrada estandar, hacemos salto de linea y salimos del bucle
                fprintf(stdout, "\n");
                break;
            }  

            linea = tokenize(buffer);  // Guardamos en linea lo que nos llega de tokenize; si es NULL o no nos llegan comandos hacemos continue 
            if(linea == NULL || linea->ncommands == 0) {
                continue;
            }
            
            // Mandatos internos (solo en el padre si no hay tuberias ni redirecciones)
          
            if (linea->ncommands == 1 && linea->redirect_input == NULL && linea->redirect_output == NULL &&
                linea->redirect_error == NULL && strcmp(linea->commands[0].argv[0], "exit") == 0) {
                break; //Exit cierra la shell
            }
            else if (linea->ncommands == 1 && linea->redirect_input == NULL && linea->redirect_output == NULL &&
                linea->redirect_error == NULL && strcmp(linea->commands[0].argv[0], "cd") == 0) {
                cd(linea, 0); //Pasamos indice 0 porque solo hay un mandato
            }
            else if (linea->ncommands == 1 && linea->redirect_input == NULL && linea->redirect_output == NULL &&
                linea->redirect_error == NULL && strcmp(linea->commands[0].argv[0], "umask") == 0) {
                mi_umask(linea, 0);
            }
            else if (linea->ncommands == 1 && linea->redirect_input == NULL && linea->redirect_output == NULL &&
                linea->redirect_error == NULL && strcmp(linea->commands[0].argv[0], "jobs") == 0) {
                jobs();
            }
            else if (linea->ncommands == 1 && linea->redirect_input == NULL && linea->redirect_output == NULL &&
                linea->redirect_error == NULL && strcmp(linea->commands[0].argv[0], "bg") == 0) {
                bg(linea, 0);
            }


            else { // Mandatos externos
                 pids = malloc(linea->ncommands * sizeof(pid_t));

                for(i = 0; i < linea->ncommands; i++) {
                    if(i < linea->ncommands - 1) {
                        if(pipe(fd) < 0) {
                            perror("pipe");
                            exit(1);
                        }
                    }

                    pid = fork();

                    if(pid < 0) {
                        fprintf(stderr, "Fallo el fork()\n");
                        exit(-1);
                    }
                    else if(pid == 0) { //Codigo hijo
                        if(i > 0) { //Si no es el primer mandato, conectamos la entrada a la tuberia anterior
                            dup2(fd_entrada, STDIN_FILENO); //Redirigimos la entrada estandar al extremo de lectura anterior
                            close(fd_entrada); //Cerramos el descriptor porque ya lo hemos duplicado
                        }
                        if(i < linea->ncommands - 1) { //Si no es el ultimo mandato, conectamos la salida a la tuberia siguiente
                            dup2(fd[1], STDOUT_FILENO); //Redirigimos la salida estandar al extremo de escritura
                            close(fd[0]); //Cerramos el extremo de lectura porque este hijo no lo usa
                            close(fd[1]); //Cerramos el extremo de escritura porque ya esta duplicado
                        }

                        if (i == 0 && linea->redirect_input != NULL) { //Si es el primer mandato y hay redireccion de entrada (<)
                            fd_redir = open(linea->redirect_input, O_RDONLY); //Abrimos el fichero en modo lectura
                            if (fd_redir < 0) {
                                fprintf(stderr, "%s: Error. %s\n", linea->redirect_input, strerror(errno));
                                exit(1);
                            }
                            dup2(fd_redir, STDIN_FILENO); //Redirigimos la entrada estandar al fichero
                            close(fd_redir); //Cerramos el descriptor porque ya esta duplicado
                        }

                        if (i == linea->ncommands - 1 && linea->redirect_output != NULL) { //Si es el ultimo mandato y hay redireccion de salida (>)
                            fd_redir = open(linea->redirect_output, O_WRONLY | O_CREAT | O_TRUNC, 0666); //Abrimos o creamos el fichero para escribir
                            if (fd_redir < 0) {
                                fprintf(stderr, "%s: Error. %s\n", linea->redirect_output, strerror(errno));
                                exit(1);
                            }
                            dup2(fd_redir, STDOUT_FILENO); //Redirigimos la salida estandar al fichero
                            close(fd_redir); //Cerramos el descriptor porque ya esta duplicado
                        }

                        if (i == linea->ncommands - 1 && linea->redirect_error != NULL) { //Si es el ultimo mandato y hay redireccion de error (>&)
                            fd_redir = open(linea->redirect_error, O_WRONLY | O_CREAT | O_TRUNC, 0666); //Abrimos o creamos el fichero para guardar errores
                            if (fd_redir < 0) {
                                fprintf(stderr, "%s: Error. %s\n", linea->redirect_error, strerror(errno));
                                exit(1);
                            }
                            dup2(fd_redir, STDERR_FILENO); //Redirigimos la salida de error al fichero
                            close(fd_redir); //Cerramos el descriptor porque ya esta duplicado
                        }

                        if (strcmp(linea->commands[i].argv[0], "exit") == 0) { //En una tuberia exit solo cierra este hijo, no la shell padre
                            exit(0);
                        }
                        else if (strcmp(linea->commands[i].argv[0], "cd") == 0) { //Cambia de directorio solo dentro de este hijo temporal
                            cd(linea, i);
                            exit(0);
                        }
                        else if (strcmp(linea->commands[i].argv[0], "umask") == 0) { //Consulta o cambia la mascara solo en este hijo
                            mi_umask(linea, i);
                            exit(0);
                        }
                        else if (strcmp(linea->commands[i].argv[0], "jobs") == 0) { //Imprime los trabajos por la tuberia hacia el siguiente mandato
                            jobs();
                            exit(0);
                        }
                        else if (strcmp(linea->commands[i].argv[0], "bg") == 0) { //Reanuda el trabajo indicado y sale del hijo
                            bg(linea, i);
                            exit(0);
                        }

                        if(linea->commands[i].filename == NULL) {
                            fprintf(stderr, "%s: No se encuentra el mandato\n", linea->commands[i].argv[0]);
                            exit(1);
                        }
                        if (linea->background) {
                            signal(SIGINT, SIG_IGN);
                            signal(SIGQUIT, SIG_IGN);
                            signal(SIGTSTP, SIG_IGN);
                        } else {
                            signal(SIGINT, SIG_DFL);
                            signal(SIGQUIT, SIG_DFL);
                            signal(SIGTSTP, SIG_DFL);
                        }
                        execv(linea->commands[i].filename, linea->commands[i].argv);
                        perror("execv");
                        exit(1);
                    }
                    else {
                        pids[i] = pid;

                        if(i > 0) {
                            close(fd_entrada);
                        }
                        if(i < linea->ncommands - 1) {
                            close(fd[1]);
                            fd_entrada = fd[0];
                        }
                    }
                }

                if (!linea->background) {
                    pids_fg = pids;
                    num_fg = linea->ncommands;
                    parado = 0;

                    for (i = 0; i < linea->ncommands; i++) {
                        waitpid(pids[i], &status, WUNTRACED);

                        if (WIFSTOPPED(status)) {
                            parado = 1;
                            break; // Si se paró con Ctrl+Z, dejamos de esperar
                        }
                    }

                    pids_fg = NULL;
                    num_fg = 0;

                    if (parado == 1) {
                    // Guardamos el trabajo como STOPPED y NO hacemos free(pids)
                        registrar_job(pids, linea->ncommands, buffer, STOPPED);
                    } else {
                    // Terminó normal o con Ctrl+C: liberamos memoria
                    free(pids);
                    }
                } else {
                // Llevaba &: guardamos el trabajo como RUNNING 
                    registrar_job(pids, linea->ncommands, buffer, RUNNING);
                        }
            }
        }

        for (i = 0; i < MAX_JOBS; i++) { //Liberamos la memoria de los trabajos que se queden activos al salir
            if (lista_jobs[i].estado != LIBRE && lista_jobs[i].pids != NULL) {
                free(lista_jobs[i].pids);
            }
        }

        return 0;
    }