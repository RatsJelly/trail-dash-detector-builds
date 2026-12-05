// fw 2.26: see ecdh.h.
#include "ecdh.h"
#if defined(ESP_PLATFORM)
#include "mbedtls/ecdh.h"
#include "mbedtls/ecp.h"
#include "mbedtls/bignum.h"
#include "esp_random.h"
static int rng(void*, unsigned char* b, size_t n) { esp_fill_random(b, n); return 0; }   // hardware RNG (radio is on)
bool ecdhP256(const uint8_t peer[65], uint8_t mine[65], uint8_t shared[32]) {
    mbedtls_ecp_group grp; mbedtls_mpi d, z; mbedtls_ecp_point q, p;
    mbedtls_ecp_group_init(&grp); mbedtls_mpi_init(&d); mbedtls_mpi_init(&z); mbedtls_ecp_point_init(&q); mbedtls_ecp_point_init(&p);
    size_t olen = 0;
    const bool ok = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1) == 0
        && mbedtls_ecp_point_read_binary(&grp, &p, peer, 65) == 0
        && mbedtls_ecp_check_pubkey(&grp, &p) == 0
        && mbedtls_ecp_gen_keypair(&grp, &d, &q, rng, nullptr) == 0
        && mbedtls_ecdh_compute_shared(&grp, &z, &p, &d, rng, nullptr) == 0
        && mbedtls_mpi_write_binary(&z, shared, 32) == 0
        && mbedtls_ecp_point_write_binary(&grp, &q, MBEDTLS_ECP_PF_UNCOMPRESSED, &olen, mine, 65) == 0 && olen == 65;
    mbedtls_ecp_point_free(&p); mbedtls_ecp_point_free(&q); mbedtls_mpi_free(&z); mbedtls_mpi_free(&d); mbedtls_ecp_group_free(&grp);
    return ok;
}
#elif defined(TD_HOST_OPENSSL)
#include <openssl/ec.h>
#include <openssl/ecdh.h>
#include <openssl/obj_mac.h>
bool ecdhP256(const uint8_t peer[65], uint8_t mine[65], uint8_t shared[32]) {
    EC_KEY* k = EC_KEY_new_by_curve_name(NID_X9_62_prime256v1);
    const EC_GROUP* g = EC_KEY_get0_group(k);
    EC_POINT* p = EC_POINT_new(g);
    bool ok = EC_POINT_oct2point(g, p, peer, 65, nullptr) == 1 && EC_POINT_is_on_curve(g, p, nullptr) == 1
        && EC_KEY_generate_key(k) == 1
        && EC_POINT_point2oct(g, EC_KEY_get0_public_key(k), POINT_CONVERSION_UNCOMPRESSED, mine, 65, nullptr) == 65
        && ECDH_compute_key(shared, 32, p, k, nullptr) == 32;
    EC_POINT_free(p); EC_KEY_free(k);
    return ok;
}
#else
bool ecdhP256(const uint8_t*, uint8_t*, uint8_t*) { return false; }   // the screen sim: no claims
#endif
