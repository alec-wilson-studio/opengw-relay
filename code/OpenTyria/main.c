#pragma once

static const char *addresses[] = {
    "127.0.0.1:6112",
    "127.0.0.1:6113",
};

bool volatile keep_running = true;

static void signal_handler(int signum)
{
    UNREFERENCED_PARAMETER(signum);
    keep_running = false;
}

int main(int argc, char **argv)
{
    signal(SIGINT, signal_handler);

    int ret;
    if ((ret = sys_init()) != 0) {
        return 1;
    }

    for (int idx = 1; idx < argc; ++idx) {
        log_info("Param %d is: '%s'", idx, argv[idx]);
    }

    mbedtls_mpi_init(&prime_modulus);
    mbedtls_mpi_init(&server_private);

    const char *prime_modulus_ascii = "12548770858977276868593127523013925253234082254150222997258247332794722265542219924460671706778938624433218352274658845047845429417349069010354160203781543";
    if ((ret = mbedtls_mpi_read_string(&prime_modulus, 10, prime_modulus_ascii)) != 0) {
        log_error("failed to read the prime modulus '%s'", prime_modulus_ascii);
        return 1;
    }

    const char *server_private_ascii = "6868859218982256745492383508392772992672374101579678465164168280274174668976801586245325545392730315871497329009676963657660756006061935803898314854790265";
    if ((ret = mbedtls_mpi_read_string(&server_private, 10, server_private_ascii)) != 0) {
        log_error("failed to read the server private '%s'", server_private_ascii);
        return 1;
    }

    GameSrv_LoadPlayerCommandsBesideBinary(argc > 0 ? argv[0] : NULL);
    GameSrv_RelayLogicStart(); // milestone: the logic wire listens from the start, not from the first Play

    AuthSrv server;
    if (AuthSrv_Setup(&server) != 0) {
        log_error("Failed to initialize a server");
        return 1;
    }

    for (size_t idx = 0; idx < ARRAY_SIZE(addresses); ++idx) {
        const char *addr = addresses[idx];
        if (AuthSrv_Bind(&server, addr, strlen(addr)) != ERR_OK) {
            log_error("Failed to bind the address '%s'", addr);
            return 1;
        }
    }

    const char addr[] = "127.0.0.1:1337";
    if (AuthSrv_Bind(&server, addr, sizeof(addr) - 1) != ERR_OK) {
        log_error("Failed to bind the internal address '%s'", addr);
        return 1;
    }

    if (!parse_addr(&server.internal_address, addr, sizeof(addr) - 1)) {
        log_error("Failed to parse the internal address '%s'", addr);
        return 1;
    }

    while (keep_running) {
        AuthSrv_Update(&server);
    }

    if ((ret = sys_free()) != 0) {
        log_warn("Didn't unitialize correctly (ret: %d)", ret);
    }

    return 0;
}
