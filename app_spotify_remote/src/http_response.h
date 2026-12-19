// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
#ifndef HTTP_RESPONSE_H_
#define HTTP_RESPONSE_H_

/*
 * Incremental HTTP/1.1 response parser: status line, headers, and a body
 * delimited by Content-Length, chunked transfer encoding or the end of the
 * connection. The body is stored NUL terminated; a body longer than the
 * buffer is truncated.
 */

#include <stdint.h>

#define HTTP_INCOMPLETE  (0)
#define HTTP_COMPLETE    (1)
#define HTTP_ERROR       (-1)

#define HTTP_LINE_MAX    (256)

typedef struct {
  int state;
  int status;                 // HTTP status code
  int keep_alive;             // The connection may be used for another request
  int chunked;
  long content_length;        // -1 if not given
  unsigned long chunk_left;
  unsigned long body_received; // Body bytes received, stored or not
  unsigned retry_after;       // Retry-After header, seconds, or 0
  char line[HTTP_LINE_MAX];
  unsigned line_len;
  char *body;
  unsigned body_max;          // Including the NUL
  unsigned body_len;
  int body_truncated;
} http_response_t;

/** Prepare to parse a response into body[body_max]. */
void http_response_init(http_response_t *r, char *body, unsigned body_max);

/** Parse received data. Returns HTTP_INCOMPLETE, HTTP_COMPLETE or
 *  HTTP_ERROR. Data after a complete response is ignored. */
int http_response_feed(http_response_t *r, const uint8_t *data, unsigned len);

/** The connection closed. Returns HTTP_COMPLETE if the response was
 *  complete or delimited by the close, otherwise HTTP_ERROR. */
int http_response_eof(http_response_t *r);

#endif // HTTP_RESPONSE_H_
