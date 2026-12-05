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



    int main (void) {
        char buffer[1024]; //Buffer donde almacenamos lo que nos llega por entrada estandar y que le pasamos a tokenize
        pid_t pid; //Proceso para crear hijo
        tline *linea; //Variable de tipo puntero a linea que usamos para apuntar a la funcion tokenize()
        int i;

        signal(SIGQUIT, SIG_IGN);
        signal(SIGINT, manejador_sigint);
        signal(SIGTSTP, manejador_sigtstp);

        while(1) {
            fprintf(stdout, "msh> "); //Empezamos imprimiendo el prompt "msh>"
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


            else { //Mandatos externos 
                int fd_redir;
                int fd[2];
                int fd_entrada = -1;
                pid_t *pids = malloc(linea->ncommands * sizeof(pid_t));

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
                    // Registramos los procesos actuales como foreground para los manejadores
                    pids_fg = pids;
                    num_fg = linea->ncommands;

                    for (i = 0; i < linea->ncommands; i++) {
                        int status;
                        // WUNTRACED permite que waitpid termine si el hijo se para con Ctrl+Z
                        waitpid(pids[i], &status, WUNTRACED);

                        if (WIFSTOPPED(status)) {
                            // Aquí el hijo ha sido parado por Ctrl+Z (más adelante lo guardarás para 'jobs' y 'bg')
                        }
                    }

                    // Limpiamos el registro de foreground
                    pids_fg = NULL;
                    num_fg = 0;
                    free(pids);
                } else {
                    // En background NO esperamos con waitpid
                    // (Aquí guardarás 'pids' en tu lista de jobs; si aún no tienes jobs, haz free(pids))
                    free(pids);
                }
            }
        }

        return 0;
    }