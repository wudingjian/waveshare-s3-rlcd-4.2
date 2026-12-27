#pragma once

// ============================================================
// 公开的板级配置
//
// 此文件不含天气或 Memos 凭证，可以提交到公开仓库。
// 天气 API Key/Host、Memos 地址/Token 只能通过设备配网页写入 NVS；
// 不要重新向此文件添加密钥、令牌或私有服务地址。
//
// 配网入口：连接设备热点后打开 http://192.168.4.1
// ============================================================

// 时区配置
// 格式参考：https://www.gnu.org/software/libc/manual/html_node/TZ-Variable.html
// 常见值：
//   中国 (UTC+8):  "CST-8"
//   日本 (UTC+9):  "JST-9"
//   美西 (UTC-8):  "PST8PDT"
//   美东 (UTC-5):  "EST5EDT"
#define TIMEZONE_STRING     "CST-8"

// NTP 时间同步服务器
// 国内推荐：ntp.aliyun.com / ntp.tencent.com
// 海外推荐：pool.ntp.org / time.google.com
#define NTP_SERVER          "ntp.aliyun.com"

// Memos 只读页面：抓取条数与刷新周期（非敏感配置）
// 服务器地址和访问令牌由设备配网页写入 NVS，不在此处配置。
#ifndef MEMOS_FETCH_LIMIT
#define MEMOS_FETCH_LIMIT   5
#endif
#ifndef MEMOS_REFRESH_MINUTES
#define MEMOS_REFRESH_MINUTES 10
#endif
