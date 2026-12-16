/* Tests for the Dreamcast Now profile helpers (dcprof.h): Gravatar's email
 * hash, reading what wget -S leaves of the site's form fragment (synthetic
 * fixtures shaped like the live one, no real tokens), and the body posted
 * back. */
#include <string.h>
#include "test.h"
#include "dcprof.h"

/* the fragment as wget -S -O - leaves it on one pipe: head lines indented
 * by two spaces, then the body (the shape of the live page, 2026-12-16) */
static const char frag_head[] =
    "  HTTP/1.1 200 OK\n"
    "  content-type: text/html; charset=utf-8\n"
    "  vary: Cookie\n"
    "  set-cookie: csrftoken=AbCdEf0123456789ghIJklMNopQRstUV; expires=Wed, 15 Dec 2027 17:36:14 GMT; Max-Age=31449600; Path=/; SameSite=Lax\n"
    "  Content-Length: 1291\n"
    "\n";
static const char frag_body[] =
    "<div class=\"row\">\n"
    "<form method=\"POST\" action=\"/now/configure/9941796663f052add3a4db47214b091ff28d4a5eff04494417f9ee32a1cacc3c/\" id=\"configure-form\" class=\"col s12\">\n"
    "    <input type=\"hidden\" name=\"csrfmiddlewaretoken\" value=\"TOKENtoken0123456789-_TOKENtoken\">\n"
    "    <div class=\"row\">\n"
    "        <div class=\"input-field col s12\">\n"
    "        <input type=\"text\" name=\"username\" value=\"Sonic &amp; &lt;Tails&gt; &quot;&#x27;&#39;&#233;&#x1F3AE;\" maxlength=\"500\" required id=\"id_username\">\n"
    "        <label for=\"id_username\">Username:</label>\n"
    "        </div>\n"
    "    </div>\n"
    "            <input type=\"hidden\" name=\"email_hash\" value=\"e746cb70e62e314711a4ecc2a3ca1a98\" id=\"id_email_hash\">\n"
    "            <input type=\"text\" id=\"gravatar-email\" />\n"
    "            <input type=\"submit\" class=\"btn blue darken-2\" value=\"Update\" id=\"update-button\" />\n"
    "</form>\n"
    "</div>\n";

static void parse_str(const char *s, dcprof_page_t *p) { dcprof_parse(s, strlen(s), p); }

static void test_email_hash(void)
{
    char h[33];
    /* Gravatar's own example, with white space around and capitals */
    CHECK_EQ_I(dcprof_email_hash("  MyEmailAddress@example.com ", 29, h), 1);
    CHECK(strcmp(h, "0bc83cb571cd1c50ba6f3e8a78ef1346") == 0);
    CHECK_EQ_I(dcprof_email_hash("myemailaddress@example.com", 26, h), 1);
    CHECK(strcmp(h, "0bc83cb571cd1c50ba6f3e8a78ef1346") == 0);
    CHECK_EQ_I(dcprof_email_hash("\t\r\nMYEMAILADDRESS@EXAMPLE.COM\v\f", 31, h), 1);
    CHECK(strcmp(h, "0bc83cb571cd1c50ba6f3e8a78ef1346") == 0);
    /* nothing left: no hash, keep the picture */
    CHECK_EQ_I(dcprof_email_hash(" \t ", 3, h), 0);
    CHECK(h[0] == 0);
    CHECK_EQ_I(dcprof_email_hash("", 0, h), 0);
    CHECK(h[0] == 0);
    /* MD5 of the empty string is not what blank gives; one letter is hashed as it is */
    CHECK_EQ_I(dcprof_email_hash("A", 1, h), 1);
    CHECK(strcmp(h, "0cc175b9c0f1b6a831c399e269772661") == 0);   /* md5("a") */
    /* only the given length is read */
    CHECK_EQ_I(dcprof_email_hash("aXYZ", 1, h), 1);
    CHECK(strcmp(h, "0cc175b9c0f1b6a831c399e269772661") == 0);
}

static void test_url(void)
{
    char u[DCPROF_URL_MAX];
    dcprof_url("9941796663f052add3a4db47214b091ff28d4a5eff04494417f9ee32a1cacc3c", u);
    CHECK(strcmp(u, "http://dreamcast.online/now/configure/9941796663f052add3a4db47214b091ff28d4a5eff04494417f9ee32a1cacc3c/") == 0);
    CHECK_EQ_I(strlen(u) + 1, DCPROF_URL_MAX);
}

static void test_parse(void)
{
    static char text[4096];
    dcprof_page_t p;

    snprintf(text, sizeof text, "%s%s", frag_head, frag_body);
    parse_str(text, &p);
    CHECK_EQ_I(p.status, 200);
    CHECK(strcmp(p.cookie, "AbCdEf0123456789ghIJklMNopQRstUV") == 0);
    CHECK(strcmp(p.token, "TOKENtoken0123456789-_TOKENtoken") == 0);
    /* every reference the site's escaping makes, and numeric ones to UTF-8 */
    CHECK(strcmp(p.user, "Sonic & <Tails> \"''\xc3\xa9\xf0\x9f\x8e\xae") == 0);
    CHECK(strcmp(p.hash, "e746cb70e62e314711a4ecc2a3ca1a98") == 0);

    /* a profile never set: no value at all on either field */
    parse_str("  HTTP/1.1 200 OK\n  Set-Cookie: csrftoken=abc\n\n"
              "<input type=\"hidden\" name=\"csrfmiddlewaretoken\" value=\"t1\">"
              "<input type=\"text\" name=\"username\" maxlength=\"500\" required id=\"id_username\">"
              "<input type=\"hidden\" name=\"email_hash\" id=\"id_email_hash\">", &p);
    CHECK(strcmp(p.cookie, "abc") == 0 && strcmp(p.token, "t1") == 0);
    CHECK(p.user[0] == 0 && p.hash[0] == 0);

    /* attributes in another order, single quotes, no quotes, capital header
     * name, spaces around '=', the cookie not first of its kind */
    parse_str("  HTTP/1.0 302 Found\n  Location: /x\n  HTTP/1.1 200 OK\n"
              "  Set-Cookie: sessionid=zzz; Path=/\n  SET-COOKIE:   csrftoken=QQ_-9;Path=/\n  set-cookie: csrftoken=later\n\n"
              "<input value='Amy' name='username'>"
              "<input id=id_email_hash value = abcdef name = email_hash type=hidden>"
              "<input value=\"tok\" type=hidden name=csrfmiddlewaretoken />", &p);
    CHECK_EQ_I(p.status, 200);
    CHECK(strcmp(p.cookie, "QQ_-9") == 0);
    CHECK(strcmp(p.user, "Amy") == 0 && strcmp(p.hash, "abcdef") == 0 && strcmp(p.token, "tok") == 0);

    /* the first field of a name is the one taken */
    parse_str("<input name=\"username\" value=\"first\"><input name=\"username\" value=\"second\">", &p);
    CHECK(strcmp(p.user, "first") == 0);

    /* a token or cookie that could break a header line, or too long: not taken */
    parse_str("  HTTP/1.1 200 OK\n  set-cookie: csrftoken=a\"b; Path=/\n\n"
              "<input name=\"csrfmiddlewaretoken\" value=\"x y\">", &p);
    CHECK(p.cookie[0] == 0 && p.token[0] == 0);
    {
        static char big[600];
        memset(text, 0, sizeof text);
        memset(big, 'k', DCPROF_TOKEN_MAX + 1); big[DCPROF_TOKEN_MAX + 1] = 0;
        snprintf(text, sizeof text, "  set-cookie: csrftoken=%s\n\n<input name=csrfmiddlewaretoken value=%s>", big, big);
        parse_str(text, &p);
        CHECK(p.cookie[0] == 0 && p.token[0] == 0);
        big[DCPROF_TOKEN_MAX] = 0;          /* exactly the most */
        snprintf(text, sizeof text, "  set-cookie: csrftoken=%s\n\n<input name=csrfmiddlewaretoken value=%s>", big, big);
        parse_str(text, &p);
        CHECK_EQ_I(strlen(p.cookie), DCPROF_TOKEN_MAX);
        CHECK_EQ_I(strlen(p.token), DCPROF_TOKEN_MAX);
    }

    /* a name longer than the field takes, once decoded: none */
    {
        static char big[2 * DCPROF_USER_MAX];
        memset(big, 'n', DCPROF_USER_MAX); big[DCPROF_USER_MAX] = 0;
        snprintf(text, sizeof text, "<input name=username value=\"%s\">", big);
        parse_str(text, &p);
        CHECK_EQ_I(strlen(p.user), DCPROF_USER_MAX);
        strcpy(big + DCPROF_USER_MAX - 1, "&amp;&amp;");   /* 501 once decoded */
        snprintf(text, sizeof text, "<input name=username value=\"%s\">", big);
        parse_str(text, &p);
        CHECK(p.user[0] == 0);
    }

    /* what is not a reference stays as it is */
    parse_str("<input name=username value=\"a&b &amp c&#; d&#0; e&#xD800; f&nbsp; &#1114112;\">", &p);
    CHECK(strcmp(p.user, "a&b &amp c&#; d&#0; e&#xD800; f&nbsp; &#1114112;") == 0);

    /* an error page: its status, no form */
    parse_str("  HTTP/1.1 403 Forbidden\n  content-type: text/html\n\nwget: server returned error: HTTP/1.1 403 Forbidden\n", &p);
    CHECK_EQ_I(p.status, 403);
    CHECK(p.token[0] == 0 && p.cookie[0] == 0);

    /* nothing, or something cut short */
    dcprof_parse("", 0, &p);
    CHECK(p.status == 0 && !p.cookie[0] && !p.token[0] && !p.user[0] && !p.hash[0]);
    parse_str("<input name=\"username\" value=\"unterminated", &p);
    CHECK(strcmp(p.user, "unterminated") == 0);
    parse_str("<input name=", &p);
    CHECK(p.user[0] == 0);
    parse_str("  HTTP/1.1", &p);
    CHECK_EQ_I(p.status, 0);
    /* only the length given is read */
    dcprof_parse(text, 0, &p);
    CHECK(p.user[0] == 0);
}

static void test_body(void)
{
    char b[DCPROF_BODY_MAX];
    static char user[DCPROF_USER_MAX + 1], hash[DCPROF_HASH_MAX + 1], tok[DCPROF_TOKEN_MAX + 1];
    int n;

    n = dcprof_body("tok", "Sonic & Tails=1+1 \xc3\xa9", "0bc83cb571cd1c50ba6f3e8a78ef1346", b, sizeof b);
    CHECK(strcmp(b, "csrfmiddlewaretoken=tok&username=Sonic+%26+Tails%3D1%2B1+%C3%A9&email_hash=0bc83cb571cd1c50ba6f3e8a78ef1346") == 0);
    CHECK_EQ_I(n, (int)strlen(b));
    n = dcprof_body("t", "a-b_c.d*e~", "", b, sizeof b);
    CHECK(strcmp(b, "csrfmiddlewaretoken=t&username=a-b_c.d*e%7E&email_hash=") == 0);
    /* the largest of each fits the room the header names */
    memset(tok, 'k', DCPROF_TOKEN_MAX); memset(user, '&', DCPROF_USER_MAX); memset(hash, '%', DCPROF_HASH_MAX);
    n = dcprof_body(tok, user, hash, b, sizeof b);
    CHECK(n > 0 && (size_t)n < sizeof b);
    /* too small: -1 */
    CHECK_EQ_I(dcprof_body("tok", "name", "", b, 20), -1);
}

int main(void)
{
    test_email_hash();
    test_url();
    test_parse();
    test_body();
    T_REPORT("test_dcprof");
}
