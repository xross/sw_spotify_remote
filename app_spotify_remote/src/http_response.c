// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "http_response.h"

enum {
  ST_STATUS_LINE = 0,
  ST_HEADERS,
  ST_BODY_LENGTH,
  ST_BODY_CLOSE,       // Body runs to the end of the connection
  ST_CHUNK_SIZE,
  ST_CHUNK_DATA,
  ST_CHUNK_DATA_END,   // CRLF after chunk data
  ST_TRAILERS,
  ST_DONE,
  ST_ERROR
};

void http_response_init(http_response_t *r, char *body, unsigned body_max)
{
  memset(r, 0, sizeof(*r));
  r->content_length = -1;
  r->body = body;
  r->body_max = body_max;
  if (body_max > 0) {
    body[0] = '\0';
  }
}

static void body_append(http_response_t *r, const uint8_t *data, unsigned len)
{
  if (r->body_len + len + 1 > r->body_max) {
    len = (r->body_max > r->body_len + 1) ? r->body_max - r->body_len - 1 : 0;
    r->body_truncated = 1;
  }
  memcpy(r->body + r->body_len, data, len);
  r->body_len += len;
  r->body[r->body_len] = '\0';
}

static int header_is(const char *line, const char *name)
{
  const size_t n = strlen(name);
  for (size_t i = 0; i < n; i++) {
    if (tolower((unsigned char)line[i]) != tolower((unsigned char)name[i])) {
      return 0;
    }
  }
  return line[n] == ':';
}

static const char *header_value(const char *line)
{
  const char *v = strchr(line, ':') + 1;
  while (*v == ' ' || *v == '\t') {
    v++;
  }
  return v;
}

static int contains_token(const char *value, const char *token)
{
  // Case-insensitive search for token in a header value
  const size_t n = strlen(token);
  for (const char *p = value; *p; p++) {
    size_t i = 0;
    while (i < n && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)token[i])) {
      i++;
    }
    if (i == n) {
      return 1;
    }
  }
  return 0;
}

/* Handle a complete line (without CRLF). Returns the new state. */
static int handle_line(http_response_t *r)
{
  char *line = r->line;
  switch (r->state) {
    case ST_STATUS_LINE: {
      // HTTP/1.x SSS reason
      if (strncmp(line, "HTTP/1.", 7) != 0 || strlen(line) < 12) {
        return ST_ERROR;
      }
      r->keep_alive = (line[7] == '1');   // HTTP/1.1 keeps the connection by default
      r->status = atoi(line + 9);
      return ST_HEADERS;
    }

    case ST_HEADERS:
      if (line[0] == '\0') {
        // End of headers
        if (r->status == 204 || r->status == 304 || (r->status >= 100 && r->status < 200)) {
          return ST_DONE;
        }
        if (r->chunked) {
          return ST_CHUNK_SIZE;
        }
        if (r->content_length >= 0) {
          return r->content_length == 0 ? ST_DONE : ST_BODY_LENGTH;
        }
        r->keep_alive = 0;
        return ST_BODY_CLOSE;
      }
      if (header_is(line, "Content-Length")) {
        r->content_length = atol(header_value(line));
      } else if (header_is(line, "Transfer-Encoding")) {
        r->chunked = contains_token(header_value(line), "chunked");
      } else if (header_is(line, "Connection")) {
        const char *v = header_value(line);
        if (contains_token(v, "close")) {
          r->keep_alive = 0;
        } else if (contains_token(v, "keep-alive")) {
          r->keep_alive = 1;
        }
      } else if (header_is(line, "Retry-After")) {
        r->retry_after = (unsigned)atoi(header_value(line));
      }
      return ST_HEADERS;

    case ST_CHUNK_SIZE:
      r->chunk_left = strtoul(line, NULL, 16);
      return r->chunk_left == 0 ? ST_TRAILERS : ST_CHUNK_DATA;

    case ST_CHUNK_DATA_END:
      return line[0] == '\0' ? ST_CHUNK_SIZE : ST_ERROR;

    case ST_TRAILERS:
      return line[0] == '\0' ? ST_DONE : ST_TRAILERS;

    default:
      return ST_ERROR;
  }
}

int http_response_feed(http_response_t *r, const uint8_t *data, unsigned len)
{
  unsigned i = 0;
  while (i < len && r->state != ST_DONE && r->state != ST_ERROR) {
    switch (r->state) {
      case ST_BODY_LENGTH: {
        unsigned n = len - i;
        const unsigned long left = (unsigned long)r->content_length - r->body_received;
        if (n > left) {
          n = (unsigned)left;
        }
        body_append(r, data + i, n);
        i += n;
        r->body_received += n;
        if (r->body_received >= (unsigned long)r->content_length) {
          r->state = ST_DONE;
        }
        break;
      }

      case ST_BODY_CLOSE:
        body_append(r, data + i, len - i);
        i = len;
        break;

      case ST_CHUNK_DATA: {
        unsigned n = len - i;
        if (n > r->chunk_left) {
          n = (unsigned)r->chunk_left;
        }
        body_append(r, data + i, n);
        i += n;
        r->chunk_left -= n;
        if (r->chunk_left == 0) {
          r->state = ST_CHUNK_DATA_END;
        }
        break;
      }

      default: {
        // Line-based states
        const char c = (char)data[i++];
        if (c == '\r') {
          break;
        }
        if (c == '\n') {
          r->line[r->line_len] = '\0';
          r->state = handle_line(r);
          r->line_len = 0;
        } else if (r->line_len < HTTP_LINE_MAX - 1) {
          r->line[r->line_len++] = c;   // Longer header lines are truncated
        }
        break;
      }
    }
  }

  if (r->state == ST_DONE) {
    return HTTP_COMPLETE;
  }
  return r->state == ST_ERROR ? HTTP_ERROR : HTTP_INCOMPLETE;
}

int http_response_eof(http_response_t *r)
{
  r->keep_alive = 0;
  if (r->state == ST_DONE || r->state == ST_BODY_CLOSE) {
    r->state = ST_DONE;
    return HTTP_COMPLETE;
  }
  r->state = ST_ERROR;
  return HTTP_ERROR;
}
