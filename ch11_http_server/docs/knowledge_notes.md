# Chapter 11: HTTP 协议与 Web 服务器

## 1. HTTP 请求报文格式

HTTP 请求报文由四部分组成：**请求行**、**请求头部**、**空行**、**请求体**。

### 1.1 请求行（Request Line）

```
方法 URL HTTP版本\r\n
```

示例：
```
GET /index.html HTTP/1.1\r\n
POST /api/login HTTP/1.1\r\n
```

三个字段以空格分隔，行尾以 `\r\n` 结束：
- **方法（Method）**：GET、POST、HEAD、PUT、DELETE 等
- **URL（请求目标）**：请求的资源路径，可包含查询字符串（如 `/search?q=hello&page=1`）
- **HTTP版本**：通常为 `HTTP/1.0` 或 `HTTP/1.1`

### 1.2 请求头部（Headers）

```
头部字段名: 值\r\n
头部字段名: 值\r\n
...
```

示例：
```
Host: www.example.com\r\n
User-Agent: Mozilla/5.0\r\n
Accept: text/html\r\n
Content-Length: 27\r\n
Connection: keep-alive\r\n
```

每个头部占一行，格式为 `Key: Value\r\n`，Key 不区分大小写。

常见请求头：
| 头部字段 | 说明 |
|---------|------|
| Host | 请求的目标主机（HTTP/1.1 必须包含） |
| User-Agent | 客户端标识 |
| Accept | 客户端可接受的内容类型 |
| Content-Type | 请求体的类型（POST 时常用） |
| Content-Length | 请求体的字节长度 |
| Connection | 连接管理（keep-alive / close） |

### 1.3 空行

```
\r\n
```

空行标志着头部结束、请求体开始。即使没有请求体，空行也**必须**存在。

### 1.4 请求体（Body）

- GET 请求通常没有请求体
- POST 请求的请求体携带提交的数据（表单数据、JSON 等）
- 请求体的长度由 `Content-Length` 头部指定

### 1.5 完整请求示例

```
POST /api/login HTTP/1.1\r\n
Host: www.example.com\r\n
Content-Type: application/x-www-form-urlencoded\r\n
Content-Length: 27\r\n
Connection: keep-alive\r\n
\r\n
username=admin&password=123
```

---

## 2. HTTP 响应报文格式

HTTP 响应报文同样由四部分组成：**状态行**、**响应头部**、**空行**、**响应体**。

### 2.1 状态行（Status Line）

```
HTTP版本 状态码 原因短语\r\n
```

示例：
```
HTTP/1.1 200 OK\r\n
HTTP/1.1 404 Not Found\r\n
```

- **HTTP版本**：与请求中的版本对应
- **状态码（Status Code）**：三位数字，指示请求处理结果
- **原因短语（Reason Phrase）**：状态码的文字描述，供人阅读

### 2.2 响应头部

```
Content-Type: text/html; charset=utf-8\r\n
Content-Length: 1234\r\n
Server: MyHTTPServer/1.0\r\n
Connection: keep-alive\r\n
```

常见响应头：
| 头部字段 | 说明 |
|---------|------|
| Content-Type | 响应体的 MIME 类型 |
| Content-Length | 响应体字节数 |
| Server | 服务器软件标识 |
| Connection | 连接管理 |
| Location | 重定向目标 URL（配合 3xx 状态码） |
| Last-Modified | 资源最后修改时间 |

### 2.3 空行与响应体

空行之后是响应体，即服务器返回的实际内容（HTML、JSON、图片等）。

### 2.4 完整响应示例

```
HTTP/1.1 200 OK\r\n
Content-Type: text/html; charset=utf-8\r\n
Content-Length: 45\r\n
Connection: keep-alive\r\n
\r\n
<html><body><h1>Hello World</h1></body></html>
```

---

## 3. GET / POST / HEAD 方法

### 3.1 GET

- **语义**：获取指定资源的表示
- **特点**：
  - 参数通过 URL 查询字符串传递（`/search?q=hello`）
  - 没有请求体（规范允许但不推荐）
  - 幂等、安全（不应产生副作用）
  - 可被缓存、可被书签保存
- **使用场景**：获取网页、图片、API 查询

### 3.2 POST

- **语义**：向服务器提交数据，通常会导致状态变化或副作用
- **特点**：
  - 数据放在请求体中
  - 必须设置 `Content-Type` 和 `Content-Length`
  - 非幂等（重复提交可能产生不同结果）
  - 不可被缓存
- **常见 Content-Type**：
  - `application/x-www-form-urlencoded`：表单提交，数据格式为 `key1=value1&key2=value2`
  - `application/json`：JSON 格式数据
  - `multipart/form-data`：文件上传
- **使用场景**：登录、注册、文件上传、数据提交

### 3.3 HEAD

- **语义**：与 GET 相同，但服务器**只返回响应头，不返回响应体**
- **特点**：
  - 响应中不包含 Body
  - 响应头与 GET 请求的响应头完全一致（包括 Content-Length）
  - 用于检查资源是否存在、获取资源元信息
- **使用场景**：
  - 检查链接是否有效（避免下载整个页面）
  - 获取文件大小（通过 Content-Length）
  - 检查资源是否被修改

---

## 4. 状态码

HTTP 状态码分为五大类：

| 范围 | 类别 | 说明 |
|------|------|------|
| 1xx | 信息性 | 请求已接收，继续处理 |
| 2xx | 成功 | 请求已被成功处理 |
| 3xx | 重定向 | 需要后续操作以完成请求 |
| 4xx | 客户端错误 | 请求包含语法错误或无法实现 |
| 5xx | 服务器错误 | 服务器处理请求时发生内部错误 |

### 常见状态码详解

#### 200 OK
- 请求成功，服务器返回请求的资源
- GET 返回资源内容，POST 返回操作结果

#### 301 Moved Permanently（永久重定向）
- 资源已被永久移动到新位置
- 响应中包含 `Location` 头指定新 URL
- 客户端（及搜索引擎）应更新书签/链接
- 后续请求应使用新 URL

#### 302 Found（临时重定向）
- 资源临时被移到另一个 URL
- 响应中包含 `Location` 头
- 客户端后续请求仍应使用原 URL
- 常用于登录后跳转

#### 304 Not Modified（未修改）
- 配合条件请求使用（`If-Modified-Since`、`If-None-Match`）
- 表示资源未被修改，客户端可使用本地缓存
- 响应不包含 Body，节省带宽

#### 400 Bad Request（请求错误）
- 请求报文存在语法错误
- 服务器无法理解请求
- 例：请求行格式错误、缺少必要头部

#### 403 Forbidden（禁止访问）
- 服务器理解请求，但拒绝执行
- 与身份认证无关（认证不会改变结果）
- 例：文件权限不允许读取、访问受限目录

#### 404 Not Found（未找到）
- 请求的资源在服务器上不存在
- 最常见的错误状态码
- 可能是 URL 拼写错误或资源已被删除

#### 500 Internal Server Error（内部服务器错误）
- 服务器遇到未预期的情况，无法完成请求
- 通常是服务器端代码的 bug
- 客户端无法解决此问题

---

## 5. Content-Length 与 chunked 传输编码

### 5.1 固定长度：Content-Length

```
Content-Length: 1234\r\n
```

- 明确指定响应体的字节数
- 接收方读取指定字节数后即知道报文结束
- 适用于已知大小的资源（静态文件等）
- 发送方必须确保实际发送的字节数与声明一致

### 5.2 分块传输：Transfer-Encoding: chunked

当响应体大小无法预先确定时（动态生成内容），使用分块传输：

```
Transfer-Encoding: chunked\r\n
\r\n
1a\r\n                         ← 块大小（十六进制）= 26字节
This is the first chunk.\r\n  ← 块数据
10\r\n                         ← 块大小 = 16字节
Second chunk here\r\n         ← 块数据
0\r\n                          ← 终止块（大小为0）
\r\n                           ← 结束
```

每个块由**块大小（十六进制）+ \r\n + 块数据 + \r\n** 组成。
最后一个块的大小为 0，表示传输结束。

### 5.3 使用场景对比

| 特性 | Content-Length | chunked |
|------|---------------|---------|
| 大小已知 | ✅ 必须已知 | ❌ 可以未知 |
| 实时生成 | ❌ 需要先生成完整内容 | ✅ 可以边生成边发送 |
| 接收端处理 | 简单，读指定字节 | 需要解析块格式 |
| 典型场景 | 静态文件 | 动态页面、流式响应 |

**注意**：`Content-Length` 和 `Transfer-Encoding: chunked` 不能同时存在。

---

## 6. keep-alive（持久连接）

### 6.1 短连接 vs 持久连接

**短连接（HTTP/1.0 默认）**：
```
客户端 → 建立TCP连接 → 发请求 → 收响应 → 关闭TCP连接
客户端 → 建立TCP连接 → 发请求 → 收响应 → 关闭TCP连接
...
（每个请求/响应都需要一次TCP三次握手 + 四次挥手）
```

**持久连接（HTTP/1.1 默认）**：
```
客户端 → 建立TCP连接 → 发请求1 → 收响应1
                      → 发请求2 → 收响应2
                      → 发请求3 → 收响应3
                      → ... → 关闭TCP连接
（多个请求/响应复用同一个TCP连接）
```

### 6.2 Connection 头部

```
Connection: keep-alive   ← 希望保持连接（HTTP/1.0 需显式声明）
Connection: close        ← 响应完成后关闭连接
```

- **HTTP/1.1** 默认启用 keep-alive，除非显式声明 `Connection: close`
- **HTTP/1.0** 默认关闭，需要显式声明 `Connection: keep-alive`

### 6.3 服务器端 keep-alive 实现要点

1. **判断是否保持连接**：
   - HTTP/1.1：默认保持，除非请求头包含 `Connection: close`
   - HTTP/1.0：默认关闭，除非请求头包含 `Connection: keep-alive`

2. **确定报文边界**：
   - 必须能准确判断每个请求/响应的结束位置
   - 使用 `Content-Length` 或 `Transfer-Encoding: chunked` 来界定

3. **超时管理**：
   - 空闲连接不能无限保持，需要设置超时时间
   - 通常 15-60 秒无新请求则关闭连接

4. **响应中声明**：
   - 如果服务器愿意保持连接，响应中设置 `Connection: keep-alive`
   - 如果服务器决定关闭，设置 `Connection: close`

---

## 7. MIME 类型

### 7.1 Content-Type 头部

```
Content-Type: type/subtype; charset=utf-8
```

MIME（Multipurpose Internet Mail Extensions）类型告诉客户端响应体的数据格式，使客户端能正确处理（渲染 HTML、显示图片、播放视频等）。

### 7.2 常见 MIME 类型

| 扩展名 | MIME 类型 | 说明 |
|--------|----------|------|
| .html, .htm | text/html | HTML 文档 |
| .css | text/css | CSS 样式表 |
| .js | application/javascript | JavaScript |
| .json | application/json | JSON 数据 |
| .xml | application/xml | XML 文档 |
| .txt | text/plain | 纯文本 |
| .png | image/png | PNG 图片 |
| .jpg, .jpeg | image/jpeg | JPEG 图片 |
| .gif | image/gif | GIF 图片 |
| .svg | image/svg+xml | SVG 图片 |
| .ico | image/x-icon | 图标 |
| .pdf | application/pdf | PDF 文档 |
| .zip | application/zip | ZIP 压缩 |
| .mp4 | video/mp4 | MP4 视频 |
| .mp3 | audio/mpeg | MP3 音频 |

### 7.3 从文件扩展名确定 MIME 类型

服务器实现中通常维护一个扩展名到 MIME 类型的映射表：

```c
/* Pseudo code */
const char *get_mime_type(const char *filename) {
    const char *ext = strrchr(filename, '.');
    if (!ext) return "application/octet-stream";

    if (strcmp(ext, ".html") == 0) return "text/html";
    if (strcmp(ext, ".css") == 0)  return "text/css";
    if (strcmp(ext, ".js") == 0)   return "application/javascript";
    /* ... */

    return "application/octet-stream";  /* default: binary */
}
```

当无法确定类型时，使用 `application/octet-stream`（通用二进制流），浏览器通常会提示下载。

---

## 8. URL 解析

### 8.1 URL 结构

```
http://host:port/path?query#fragment
```

对于 HTTP 请求行中的 URL，通常只包含 path 和 query 部分：
```
/path/to/resource?key1=value1&key2=value2
```

### 8.2 路径提取

从请求 URL 中提取路径部分：
```
/index.html             → path = "/index.html"
/api/users?id=123       → path = "/api/users", query = "id=123"
/                       → path = "/"
/images/photo.png       → path = "/images/photo.png"
```

提取方法：在 `?` 字符处分割，前半部分是 path，后半部分是 query string。

### 8.3 查询字符串解析

查询字符串格式：`key1=value1&key2=value2&key3=value3`

解析步骤：
1. 按 `&` 分割得到多个 key-value 对
2. 每个对按 `=` 分割得到 key 和 value
3. 对 key 和 value 进行 URL 解码

### 8.4 URL 编码/解码

URL 中不允许直接出现某些特殊字符，需要用 `%XX`（XX 为十六进制的字符编码）进行转义：

| 原始字符 | URL 编码 | 说明 |
|---------|---------|------|
| 空格 | %20 或 + | 最常见 |
| / | %2F | 路径分隔符 |
| ? | %3F | 查询开始 |
| & | %26 | 参数分隔 |
| = | %3D | 键值分隔 |
| # | %23 | 片段标识 |
| % | %25 | 转义字符本身 |
| 中文 | %E4%BD%A0 | UTF-8 编码后逐字节转义 |

**URL 解码算法**：
```
遍历字符串：
  如果当前字符是 '%'：
    读取后两个字符作为十六进制数
    将其转换为对应的 ASCII 字符
  如果当前字符是 '+'：
    转换为空格（仅在查询字符串中）
  否则：
    保持原样
```

### 8.5 路径安全检查

服务器必须防止**目录遍历攻击（path traversal）**：
```
GET /../../../etc/passwd HTTP/1.1    ← 恶意请求！
```

防御措施：
1. 对 URL 解码后检查是否包含 `..`
2. 将请求路径规范化（resolve symlinks）
3. 确保最终路径在 document root 之下

---

## 9. HTTP 报文解析状态机

使用**有限状态机（Finite State Machine, FSM）**逐字节或逐行解析 HTTP 请求报文，是处理 TCP 流式数据的标准方法。

### 9.1 为什么需要状态机？

TCP 是字节流协议，一个完整的 HTTP 请求可能：
- 分多次 `read()` 到达（partial read）
- 多个请求在同一次 `read()` 中到达（pipelining）

状态机可以在数据不完整时暂停解析、保存当前状态，等更多数据到达后继续。

### 9.2 状态定义

```
┌──────────────┐
│ REQUEST_LINE │ ← 初始状态：解析请求行
└──────┬───────┘
       │ 遇到 \r\n
       ▼
┌──────────────┐
│ HEADER_KEY   │ ← 解析头部字段名
└──────┬───────┘
       │ 遇到 ':'
       ▼
┌──────────────┐
│ HEADER_VALUE │ ← 解析头部字段值
└──────┬───────┘
       │ 遇到 \r\n
       ├──────────── 如果下一行不是空行 → 回到 HEADER_KEY
       ▼
┌──────────────┐
│ HEADER_DONE  │ ← 遇到空行 \r\n\r\n，头部解析完毕
└──────┬───────┘
       │ 如果有 Content-Length > 0
       ▼
┌──────────────┐
│ BODY         │ ← 读取请求体
└──────────────┘
```

### 9.3 解析流程

```c
int http_request_parse(http_request *req, const char *data, int len) {
    int i = 0;
    while (i < len) {
        switch (req->state) {
        case REQUEST_LINE:
            /* 逐字节收集直到遇到 \r\n */
            /* 解析出 method, url, version */
            break;

        case HEADER_KEY:
            /* 收集字段名直到遇到 ':' */
            break;

        case HEADER_VALUE:
            /* 跳过前导空格，收集值直到 \r\n */
            /* 如果下一行是 \r\n（空行），转到 HEADER_DONE */
            break;

        case HEADER_DONE:
            /* 检查 Content-Length */
            /* 如果有 body，转到 BODY 状态 */
            /* 否则解析完成 */
            break;

        case BODY:
            /* 读取 content_length 字节 */
            break;
        }
    }
    return i;  /* 返回已消耗的字节数 */
}
```

### 9.4 增量解析的优势

- **内存高效**：不需要一次性缓存完整请求
- **非阻塞友好**：与 epoll 配合，数据分片到达时逐步解析
- **错误检测**：每个状态都可以检查格式是否正确
- **流量控制**：可以在读取请求头后就决定是否继续（如拒绝过大的请求）

---

## 10. 静态资源服务与路由

### 10.1 文档根目录（Document Root）

HTTP 服务器将请求的 URL 路径映射到文件系统中的文件：

```
Document Root: /var/www/html/
请求: GET /index.html → 读取 /var/www/html/index.html
请求: GET /css/style.css → 读取 /var/www/html/css/style.css
请求: GET / → 读取 /var/www/html/index.html（目录默认文件）
```

### 10.2 路径映射流程

```
1. 接收请求 URL: /path/to/file
2. URL 解码（处理 %XX）
3. 安全检查（禁止 .. 路径遍历）
4. 拼接完整路径: document_root + url_path
5. 检查文件是否存在（stat()）
6. 如果是目录，尝试 path/index.html
7. 检查文件权限
8. 确定 MIME 类型
9. 读取文件内容并返回
```

### 10.3 简单路由

对于简单的静态文件服务器，路由就是 URL 到文件的映射。更复杂的服务器可能支持：

```c
/* Static file serving */
if (file_exists(document_root + url_path)) {
    serve_static_file(response, filepath);
}
/* Directory listing or index */
else if (is_directory(document_root + url_path)) {
    serve_file(response, filepath + "/index.html");
}
/* 404 Not Found */
else {
    send_error_response(response, 404);
}
```

### 10.4 响应构建流程

```
1. 设置状态行: HTTP/1.1 200 OK
2. 设置 Content-Type（根据文件扩展名）
3. 设置 Content-Length（文件大小）
4. 设置 Connection（keep-alive 或 close）
5. 设置其他头部（Server, Date 等）
6. 空行
7. 文件内容（GET 请求）或无内容（HEAD 请求）
```

### 10.5 sendfile 系统调用优化

传统方式需要将文件读入用户空间再写入 socket，存在多次数据拷贝：

```
磁盘 → 内核缓冲区 → 用户缓冲区 → 内核socket缓冲区 → 网卡
（4次上下文切换，2次不必要的拷贝）
```

`sendfile()` 实现零拷贝：

```c
#include <sys/sendfile.h>
ssize_t sendfile(int out_fd, int in_fd, off_t *offset, size_t count);
```

```
磁盘 → 内核缓冲区 → 内核socket缓冲区 → 网卡
（直接在内核空间完成，不经过用户空间）
```

适合发送静态文件，显著提高性能。

---

## 总结

| 主题 | 要点 |
|------|------|
| 请求格式 | 请求行 + 头部 + 空行 + 体 |
| 响应格式 | 状态行 + 头部 + 空行 + 体 |
| 方法 | GET（获取）、POST（提交）、HEAD（只要头部） |
| 状态码 | 2xx 成功、3xx 重定向、4xx 客户端错误、5xx 服务器错误 |
| Content-Length | 固定长度报文界定 |
| chunked | 动态内容分块传输 |
| keep-alive | HTTP/1.1 默认持久连接 |
| MIME | 根据扩展名映射 Content-Type |
| URL 解析 | 路径提取、查询参数、%XX 解码、安全检查 |
| 状态机 | 增量解析 HTTP 报文，适配 TCP 流式特性 |
| 静态服务 | 文档根 + URL 路径 → 文件系统，sendfile 优化 |
