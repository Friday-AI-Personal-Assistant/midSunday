#ifndef MIDSUNDAY_RESTORE_NATIVE_BRIDGE_H
#define MIDSUNDAY_RESTORE_NATIVE_BRIDGE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Call create only after the native broker has authenticated its pipe peer.
 * Session values are correlation data, never authentication credentials. */
void* midsunday_restore_bridge_create(uint64_t* session_id_out, uint64_t* nonce_out);

/* Feed one broker-protocol frame or fragment. NEED_MORE means more bytes are
 * required. On OK, output contains a Worker protocol request. */
int32_t midsunday_restore_bridge_accept_request(
    void* handle,
    const uint8_t* input,
    size_t input_len,
    uint8_t* output,
    size_t output_capacity,
    size_t* output_written);

/* Validate a Worker protocol response and produce its correlated broker reply. */
int32_t midsunday_restore_bridge_complete_worker(
    void* handle,
    const uint8_t* input,
    size_t input_len,
    uint8_t* output,
    size_t output_capacity,
    size_t* output_written);

/* Create a client protocol state from session values received over the
 * already-authenticated native pipe. Session values are correlation data,
 * never authentication credentials. */
void* midsunday_restore_client_create(uint64_t session_id, uint64_t nonce);

/* Encode one Ping request. output_capacity must be at least 100 bytes. */
int32_t midsunday_restore_client_create_ping(
    void* handle,
    uint8_t* output,
    size_t output_capacity,
    size_t* output_written);

/* Feed one bounded response fragment: NEED_MORE until complete, OK when its
 * session and request correlation have been validated. */
int32_t midsunday_restore_client_accept_response(
    void* handle,
    const uint8_t* input,
    size_t input_len);

/* Destroy a client state after all calls using it have finished. */
void midsunday_restore_client_destroy(void* handle);

/* Destroy only after all calls using this connection have finished. */
void midsunday_restore_bridge_destroy(void* handle);

int32_t midsunday_restore_bridge_status_ok(void);
int32_t midsunday_restore_bridge_status_need_more(void);
int32_t midsunday_restore_bridge_status_invalid_argument(void);
int32_t midsunday_restore_bridge_status_rejected(void);
int32_t midsunday_restore_bridge_status_buffer_too_small(void);
int32_t midsunday_restore_bridge_status_no_pending_request(void);
int32_t midsunday_restore_bridge_status_panic(void);

#ifdef __cplusplus
}
#endif

#endif
