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


    void cd (tline *linea) {
        char *ruta;  //Puntero donde guardaremos la direccion de memoria de la ruta
        char actual[1024]; //Char para almacenar la nueva ruta

        
        if(linea->ncommands != 1) { //Si el numero de comandos es distinto de 1, salimos. YA que el cd no se ejecuta con tuberias
            return;
        }

        if(linea->commands[0].argc == 1) { //Si el numero de comandos es 1, solo cd
            ruta = getenv("HOME"); //Guardamos en ruta el valor de la variable HOME
            if(ruta == NULL) { //Si home es nulo ERROR
                fprintf(stderr, "cd: Variable HOME no definida\n");
                return;
            }
        }
        else if(linea->commands[0].argc == 2) { //Si el usuario nos introduce una ruta destino, la asignamos a la variable ruta
            ruta = linea->commands[0].argv[1];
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


    void mi_umask(tline *linea) {
    mode_t actual;
    long valor;
    char *endptr;

    if (linea->ncommands != 1) {
        return;
    }

    if (linea->commands[0].argc == 1) {
        actual = umask(0);
        umask(actual);
        fprintf(stdout, "%04o\n", actual);
    }
    else if (linea->commands[0].argc == 2) {
        errno = 0;
        valor = strtol(linea->commands[0].argv[1], &endptr, 8);
        if (errno != 0 || *endptr != '\0' || linea->commands[0].argv[1][0] == '\0' || valor < 0 || valor > 0777) {
            fprintf(stderr, "umask: %s: valor octal inválido\n", linea->commands[0].argv[1]);
            return;
        }
        umask((mode_t)valor);
    }
    else {
        fprintf(stderr, "umask: Demasiados argumentos\n");
    }
}





// Manejador de SIGINT (Ctrl+C) en el padre
void manejador_sigint(int sig) {
    printf("\n");
    // Si NO hay comandos corriendo en primer plano, pintamos un prompt nuevo
    if (num_fg == 0) {
        printf("msh> ");
        fflush(stdout);
    }
}

// Manejador de SIGTSTP (Ctrl+Z) en el padre
void manejador_sigtstp(int sig) {
    printf("\n");
    if (num_fg > 0 && pids_fg != NULL) {
        // Si hay procesos en foreground, los paramos uno a uno
        for (int i = 0; i < num_fg; i++) {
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

    //Buscamos cuál es el número [id] más alto en uso, lo almacenamos en max_id para luego incrementarlo al añadir un nuevo trabajo
    max_id = 0;
    for (i = 0; i < MAX_JOBS; i++) { //Recorremos todos los trabajos
        if (lista_jobs[i].estado != LIBRE && lista_jobs[i].id > max_id) { //Si hemos encontrado un trabajo que no este libre y su id sea mayor a max_id(en el primer caso 0, en el segundo 1...)
            max_id = lista_jobs[i].id; //Actualizamos max_id
        }
    }

    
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
            
            // Mandatos internos
            if(strcmp(linea->commands[0].argv[0], "exit") == 0) {
                break; // Exit lo que hace es salir por tanto simplemente hacemos break; 
            }
            else if (strcmp(linea->commands[0].argv[0], "cd") == 0) {
                cd(linea);
            }
            else if (strcmp(linea->commands[0].argv[0], "umask") == 0) {
                mi_umask(linea);// llamamos a su funcion 
            }
            else if (strcmp(linea->commands[0].argv[0], "jobs") == 0) {
                // llamamos a su funcion 
            }
            else if (strcmp(linea->commands[0].argv[0], "bg") == 0) {
                // llamamos a su funcion 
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
                    else if(pid == 0) {
                        if(i > 0) {
                            dup2(fd_entrada, STDIN_FILENO);
                            close(fd_entrada);
                        }
                        if(i < linea->ncommands - 1) {
                            dup2(fd[1], STDOUT_FILENO);
                            close(fd[0]);
                            close(fd[1]);
                        }

                        if (i == 0 && linea->redirect_input != NULL) {
                            fd_redir = open(linea->redirect_input, O_RDONLY);
                            if (fd_redir < 0) {
                                fprintf(stderr, "%s: Error. %s\n", linea->redirect_input, strerror(errno));
                                exit(1);
                            }
                            dup2(fd_redir, STDIN_FILENO);
                            close(fd_redir);
                        }

                        if (i == linea->ncommands - 1 && linea->redirect_output != NULL) {
                            fd_redir = open(linea->redirect_output, O_WRONLY | O_CREAT | O_TRUNC, 0666);
                            if (fd_redir < 0) {
                                fprintf(stderr, "%s: Error. %s\n", linea->redirect_output, strerror(errno));
                                exit(1);
                            }
                            dup2(fd_redir, STDOUT_FILENO);
                            close(fd_redir);
                        }

                        if (i == linea->ncommands - 1 && linea->redirect_error != NULL) {
                            fd_redir = open(linea->redirect_error, O_WRONLY | O_CREAT | O_TRUNC, 0666);
                            if (fd_redir < 0) {
                                fprintf(stderr, "%s: Error. %s\n", linea->redirect_error, strerror(errno));
                                exit(1);
                            }
                            dup2(fd_redir, STDERR_FILENO);
                            close(fd_redir);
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
                        int status;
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

        return 0;
    }