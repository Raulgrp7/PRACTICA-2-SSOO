#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "parser.h"

int main (void) {
    char buffer[1024]; //Buffer donde almacenamos lo que nos llega por entrada estandar y que le pasamos a tokenize
    pid_t pid; //Proceso para crear hijo
    tline *linea; //Variable de tipo puntero a linea que usamos para apuntar a la funcion tokenize()
    int i;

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
            // llamamos a su funcion 
        }
        else if (strcmp(linea->commands[0].argv[0], "umask") == 0) {
            // llamamos a su funcion 
        }
        else if (strcmp(linea->commands[0].argv[0], "jobs") == 0) {
            // llamamos a su funcion 
        }
        else if (strcmp(linea->commands[0].argv[0], "bg") == 0) {
            // llamamos a su funcion 
        }


        else { // Aqui van los mandatos externos 

            for(i = 0; i < linea->ncommands; i++) {
                pid = fork();

                if(pid < 0) {
                    fprintf(stderr, "Fallo el fork()\n");
                    exit(-1);
                }
                else if(pid == 0) {
                    if(linea->commands[i].filename == NULL) {
                        fprintf(stderr, "%s: No se encuentra el mandato\n", linea->commands[i].argv[0]);
                        exit(1);
                    }
                    execv(linea->commands[i].filename, linea->commands[i].argv);
                    perror("execv");
                    exit(1);
                }
                else {
                    waitpid(pid, NULL, 0);
                }
            }
        }
    }

    return 0;
}