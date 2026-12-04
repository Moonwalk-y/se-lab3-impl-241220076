// Copyright 2026 Yin Yue (241220076). All rights reserved.
// 密码哈希：自实现 SHA-256 + 随机盐 + 迭代。
// 原型级实现（课程实验用），生产环境应换 bcrypt/argon2 等专用算法。
#ifndef SE_CORE_SHA256_H_
#define SE_CORE_SHA256_H_

#include <string>

namespace se {

// 标准 SHA-256，返回 32 字节原始摘要。
std::string Sha256Raw(const std::string& data);
// 十六进制小写摘要（64 字符）。
std::string Sha256Hex(const std::string& data);
// 16 字节随机盐（hex 编码，32 字符）。
std::string RandomSalt();
// 带盐迭代哈希：H0=SHA256(salt+pwd)，Hi=SHA256(H(i-1)+salt)，共1万轮。
std::string HashPassword(const std::string& salt,
                         const std::string& password);

}  // namespace se

#endif  // SE_CORE_SHA256_H_
