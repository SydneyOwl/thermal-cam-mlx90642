#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { REMOTE_COMMAND_LINE=48, REMOTE_EXECUTE_MS=300000 };
typedef enum { COMMAND_SAMPLE, COMMAND_NORMAL, COMMAND_WARNINGS } remote_operation_t;
typedef struct { unsigned session, lease; uint32_t id; remote_operation_t operation; } remote_command_t;

bool remote_command_parse(const char *line,size_t length,remote_command_t *command);
bool remote_command_authorized(unsigned session,unsigned granted,uint32_t now,uint32_t expires);
