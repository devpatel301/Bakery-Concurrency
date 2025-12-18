/*
 * main.c
 * Entry point for bakery concurrency simulation
 * Handles input parsing and thread creation
 */

#include "bakery.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// get elapsed time since simulation start
long get_time(void) {
    return time(NULL) - g_start_time;
}

// thread safe output with timestamp
void print_action(int id, const char* type, const char* action) {
    pthread_mutex_lock(&g_output_lock);
    printf("%ld %s %d %s\n", get_time(), type, id, action);
    fflush(stdout);
    pthread_mutex_unlock(&g_output_lock);
}

int main(void) {
    pthread_t chef_threads[NUM_CHEFS];
    int chef_ids[NUM_CHEFS];

    // storage for customer info before simulation starts
    CustomerInfo* customer_list[MAX_CUSTOMERS];
    int customer_count = 0;
    
    init_bakery();

    // start chef threads first
    for (int i = 0; i < NUM_CHEFS; i++) {
        chef_ids[i] = i + 1;  // chef IDs are 1 through 4
        if (pthread_create(&chef_threads[i], NULL, chef_thread, &chef_ids[i]) != 0) {
            perror("Failed to create chef thread");
            return 1;
        }
    }

    int arrival, id;
    char line[100];

    // phase 1: read all customer inputs before starting simulation
    while (fgets(line, sizeof(line), stdin) && customer_count < MAX_CUSTOMERS) {
        if (strncmp(line, "<EOF>", 5) == 0) {
            break;
        }

        if (sscanf(line, "%d Customer %d", &arrival, &id) == 2) {
            // allocate and initialize customer info
            CustomerInfo* c_info = (CustomerInfo*)malloc(sizeof(CustomerInfo));
            c_info->id = id;
            c_info->arrival_time = arrival;
            c_info->cake_ready = 0;
            c_info->payment_done = 0;
            c_info->on_sofa = 0;
            
            pthread_mutex_init(&c_info->state_lock, NULL);
            pthread_cond_init(&c_info->cv_wait, NULL);
            
            customer_list[customer_count] = c_info;
            customer_count++;
        }
    }

    // phase 2: start simulation clock and create customer threads
    g_start_time = time(NULL);

    for (int i = 0; i < customer_count; i++) {
        // track active customer threads
        pthread_mutex_lock(&g_customer_count_lock);
        g_customer_threads_active++;
        pthread_mutex_unlock(&g_customer_count_lock);

        // spawn customer thread
        if (pthread_create(&customer_list[i]->thread, NULL, customer_thread, customer_list[i]) != 0) {
            perror("Failed to create customer thread");
            free(customer_list[i]);
            pthread_mutex_lock(&g_customer_count_lock);
            g_customer_threads_active--;
            pthread_mutex_unlock(&g_customer_count_lock);
        }
    }

    // phase 3: wait for all customers to finish
    while (1) {
        pthread_mutex_lock(&g_customer_count_lock);
        int active_count = g_customer_threads_active;
        pthread_mutex_unlock(&g_customer_count_lock);
        
        if (active_count == 0) {
            break;
        }
        sleep(1);
    }

    // signal bakery closure to chef threads
    pthread_mutex_lock(&g_bakery.lock);
    g_bakery_open = 0;
    pthread_cond_broadcast(&g_bakery.cv_chef_task);
    pthread_mutex_unlock(&g_bakery.lock);

    // wait for chef threads to exit
    for (int i = 0; i < NUM_CHEFS; i++) {
        pthread_join(chef_threads[i], NULL);
    }

    return 0;
}
