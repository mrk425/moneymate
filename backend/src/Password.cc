/*
This file hashes passwords with bcrypt using a fresh random salt and verifies submitted passwords against stored hashes

Ensures that passwords remain secure and untrackable when stored
*/

#include "moneymate/Password.h"

#include <openssl/crypto.h>
#include <openssl/rand.h>

#include <array>
#include <stdexcept>

extern "C"
{
#include "ow-crypt.h"
}

namespace moneymate
{

    std::string hashPassword(const std::string &password)
    {
        // Every password gets a fresh random bcrypt salt; $2b$ cost 12 is encoded in the hash.
        std::array<unsigned char, 16> random{};
        if (RAND_bytes(random.data(), static_cast<int>(random.size())) != 1)
        {
            throw std::runtime_error("Could not generate password salt");
        }
        std::array<char, 32> salt{};
        if (!crypt_gensalt_rn("$2b$", 12, reinterpret_cast<const char *>(random.data()),
                              static_cast<int>(random.size()), salt.data(), static_cast<int>(salt.size())))
        {
            throw std::runtime_error("Could not create password salt");
        }
        std::array<char, 128> output{};
        if (!crypt_rn(password.c_str(), salt.data(), output.data(), static_cast<int>(output.size())))
        {
            throw std::runtime_error("Could not hash password");
        }
        return output.data();
    }

    bool verifyPassword(const std::string &password, const std::string &hash)
    {
        if (hash.size() != 60 || hash.rfind("$2b$", 0) != 0)
            return false;
        std::array<char, 128> output{};
        if (!crypt_rn(password.c_str(), hash.c_str(), output.data(), static_cast<int>(output.size())))
        {
            return false;
        }
        // Compare the complete hash without an early-exit string comparison.
        return CRYPTO_memcmp(output.data(), hash.data(), hash.size()) == 0;
    }

} // namespace moneymate
