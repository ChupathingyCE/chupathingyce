/* SPDX-FileCopyrightText: 2027 The Chupathingy contributors
   SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
   SPDX-License-Identifier: GPL-3.0-or-later */
/* Two machines' acknowledgement and message streams on a lossy wire, the
same scenario driven through Kirk's streams (stream_lab_kirk.cpp) and ours
(stream_lab_ours.c) by stream_lab.c. A side's packet is what Kirk's
link_connection_send_packet builds from those two clients (the
acknowledgement stream, the message stream, the padding bit); its read is
link_connection_read_packet's and link_connection_update_acknowledgement_stream's. */
#ifndef STREAM_LAB_H
#define STREAM_LAB_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef void (*lab_message_function)(int side, int type, int size, void const *message);
typedef void (*lab_event_function)(int side, int event, int sequence, int size, int elapsed);
void lab_initialize(void);
void lab_clock_set(uint32_t now);
void lab_side_reset(int side);
/* whether a client has data: priority (the acknowledgement stream), ordinary (the message stream), reliable */
void lab_side_has_data(int side, int *priority, int *ordinary, int *reliable);
/* a packet of at most capacity bytes: its size, or 0 */
int lab_side_send(int side, int reliable, unsigned char *buffer, int capacity);
/* a packet in: 1 accepted */
int lab_side_receive(int side, unsigned char *buffer, int size, lab_message_function message);
void lab_side_events(int side, lab_event_function event);
void lab_side_queue(int side, int type, int size, void const *message);
/* the streams' state, for the transcript */
void lab_side_state(int side, int32_t *values, int count);
int lab_message_size(int type);
#ifdef __cplusplus
}
#endif
#endif
