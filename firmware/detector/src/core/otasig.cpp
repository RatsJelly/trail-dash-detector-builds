// fw 2.20: see otasig.h. On the board: mbedtls (part of the ESP32 core). Host tests: OpenSSL (-DTD_HOST_OPENSSL).
#include "otasig.h"
#if defined(ESP_PLATFORM)
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"
#include "mbedtls/bignum.h"
bool otaSigVerify(const uint8_t pub[65], const uint8_t hash[32], const uint8_t sig[64]) {
    mbedtls_ecp_group grp; mbedtls_ecp_point q; mbedtls_mpi r, s;
    mbedtls_ecp_group_init(&grp); mbedtls_ecp_point_init(&q); mbedtls_mpi_init(&r); mbedtls_mpi_init(&s);
    const bool ok = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1) == 0
        && mbedtls_ecp_point_read_binary(&grp, &q, pub, 65) == 0
        && mbedtls_ecp_check_pubkey(&grp, &q) == 0
        && mbedtls_mpi_read_binary(&r, sig, 32) == 0 && mbedtls_mpi_read_binary(&s, sig + 32, 32) == 0
        && mbedtls_ecdsa_verify(&grp, hash, 32, &q, &r, &s) == 0;
    mbedtls_mpi_free(&s); mbedtls_mpi_free(&r); mbedtls_ecp_point_free(&q); mbedtls_ecp_group_free(&grp);
    return ok;
}
#elif defined(TD_HOST_OPENSSL)
#include <openssl/bn.h>
#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/obj_mac.h>
bool otaSigVerify(const uint8_t pub[65], const uint8_t hash[32], const uint8_t sig[64]) {
    EC_KEY* k = EC_KEY_new_by_curve_name(NID_X9_62_prime256v1);
    const EC_GROUP* g = EC_KEY_get0_group(k);
    EC_POINT* p = EC_POINT_new(g);
    bool ok = EC_POINT_oct2point(g, p, pub, 65, nullptr) == 1 && EC_KEY_set_public_key(k, p) == 1;
    if (ok) {
        ECDSA_SIG* es = ECDSA_SIG_new();
        ECDSA_SIG_set0(es, BN_bin2bn(sig, 32, nullptr), BN_bin2bn(sig + 32, 32, nullptr));
        ok = ECDSA_do_verify(hash, 32, es, k) == 1;
        ECDSA_SIG_free(es);
    }
    EC_POINT_free(p); EC_KEY_free(k);
    return ok;
}
#else
bool otaSigVerify(const uint8_t*, const uint8_t*, const uint8_t*) { return false; }   // the screen sim: no updates
#endif
