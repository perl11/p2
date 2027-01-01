# -*- mode: antlr; tab-width:8 -*-
#
# syntax-p6.y (was pvip.y from https://github.com/tokuhirom/pvip)
# perl6/raku tokens and grammar
#
# (c) 2013 by Tokuhiro Matsuno

%{
int potion_uni_ident_len(const char *s, long n, int first);
const char *potion_uni_ident_check(const char *name, int len);
static void p6_uni_warn_at(const char *file, long line, const char *name, int len);
#define p6_uni_warn(n, l) p6_uni_warn_at(G->filename, G->lineno, n, l)
static int p6_sl_name(const char *name);
static int p6_term_name(const char *name);
static int p6_after_close(struct _GREG *G);
static int p6_i_term(void);
static int p6_uop_mark(struct _GREG *G);
static int p6_uop_step(struct _GREG *G, int kind);
static int p6_uop_done(struct _GREG *G, int kind);
static int p6_qq_push(struct _GREG *G, char open);
static int p6_qq_isclose(char c);
static int p6_qq_isnestc(char c);
static int p6_qq_pop(void);
static int p6_rx_push(struct _GREG *G, char open);
static int p6_qq_drop(struct _GREG *G);
static int p6_not_after_brace(struct _GREG *G);
static struct { char text[32]; int kind; } p6_uops[32]; /* kind 0 prefix, 1 postfix, 2 infix */
static int p6_uops_n;

static int yy_uni(struct _GREG *G, int first);

#include "pvip.h"
#include "pvip_private.h"
static PVIPNode *p6_rx_node(PVIPParserContext *c, PVIPNode *adv, PVIPNode *body);
#include <assert.h>
#include <ctype.h>
/* the key of a :$x / :@x / :$.x colon pair: the variable name without sigil and twigil (Raku's key);
 * NULL for a variable node that is no named variable (it has children, no pv) */
static const char *p6_varkey(PVIPNode *v, size_t *len) {
  const char *kb;
  size_t kl;
  if (PVIP_node_category(v->type) != PVIP_CATEGORY_STRING || !v->pv) return NULL;
  kb = v->pv->buf; kl = v->pv->len;
  while (kl > 1 && (*kb == '$' || *kb == '@' || *kb == '%' || *kb == '&')) { kb++; kl--; }
  while (kl > 1 && (*kb == '.' || *kb == '!' || *kb == '*' || *kb == '?' || *kb == '^')) { kb++; kl--; }
  *len = kl;
  return kb;
}
#include <string.h>

#define YYSTYPE PVIPNode*
static int p6_has_rw; /* has $.x is rw */
static int p6_furthest; /* the furthest position the parser looked at, for the error message */
#define YY_FURTHEST(G) do { if ((G)->pos > p6_furthest) p6_furthest = (G)->pos; } while (0)
#define YY_NAME(n) PVIP_##n
#define YY_XTYPE PVIPParserContext
#define NOP() PVIP_node_new_children(&(G->data), PVIP_NODE_NOP)
#define MAYBE(n) (n) ? (n) : NOP()
#define YY_LOCAL(T) static __attribute__((unused)) T /* greg's yyerror, not used by this grammar */
#define PARSER (&(G->data))
#define NEWLINE G->data.line_number++
#define ENTER do { \
        G->data.line_number_stack_size++; \
        G->data.line_number_stack = realloc(G->data.line_number_stack, sizeof(int)*G->data.line_number_stack_size); \
        if (!G->data.line_number_stack) { \
            abort(); \
        } \
        G->data.line_number_stack[G->data.line_number_stack_size-1] = G->data.line_number; \
    } while (0)
#define LEAVE do { assert(G->data.line_number_stack_size> 0); G->data.line_number_stack_size--; } while (0)

#define CHILDREN(t)   PVIP_node_new_children(&(G->data),t)
#define CHILDREN1(t,a)   PVIP_node_new_children1(&(G->data),t,a)
#define CHILDREN2(t,a,b) PVIP_node_new_children2(&(G->data),t,a,b)
#define CHILDREN3(t,a,b,c) PVIP_node_new_children3(&(G->data),t,a,b,c)
#define CHILDREN4(t,a,b,c,d) PVIP_node_new_children4(&(G->data),t,a,b,c,d)
#define CHILDREN5(t,a,b,c,d,e) PVIP_node_new_children5(&(G->data),t,a,b,c,d,e)

/*


    A  Level             Examples
    =  =====             ========
    N  Terms             42 3.14 "eek" qq["foo"] $x :!verbose @$array
    L  Method postfix    .meth .+ .? .* .() .[] .{} .<> .«» .:: .= .^ .:
    N  Autoincrement     ++ --
    R  Exponentiation    **
    L  Symbolic unary    ! + - ~ ? | || +^ ~^ ?^ ^
    L  Multiplicative    * / % %% +& +< +> ~& ~< ~> ?& div mod gcd lcm
    L  Additive          + - +| +^ ~| ~^ ?| ?^
    L  Replication       x xx
    X  Concatenation     ~
    X  Junctive and      & (&) ∩
    X  Junctive or       | ^ (|) (^) ∪ (-)
    L  Named unary       temp let
    N  Structural infix  but does <=> leg cmp .. ..^ ^.. ^..^
    C  Chaining infix    != == < <= > >= eq ne lt le gt ge ~~ === eqv !eqv (<) (elem)
    X  Tight and         &&
    X  Tight or          || ^^ // min max
    R  Conditional       ?? !! ff fff
    R  Item assignment   = => += -= **= xx= .=
    L  Loose unary       so not
    X  Comma operator    , :
    X  List infix        Z minmax X X~ X* Xeqv ...
    R  List prefix       print push say die map substr ... [+] [*] any Z=
    X  Loose and         and andthen
    X  Loose or          or xor orelse
    X  Sequencer         <== ==> <<== ==>>
    N  Terminator        ; {...} unless extra ) ] }

*/

static int node_all_children_are(PVIPNode * node, PVIP_node_type_t type) {
    int i;
    for (i=0; i<node->children.size; ++i) {
        if (node->children.nodes[i]->type != type) {
            return 0;
        }
    }
    return 1;
}

PVIPNode *p6_anon_param(PVIPParserContext *c, char sigil);
PVIPNode *p6_indirect_node(PVIPParserContext *d, PVIPNode *sigil, PVIPNode *pre, PVIPNode *e, PVIPNode *post);
static PVIPNode *p6_uopname(PVIPParserContext *c, PVIPNode *op, int tri);
static PVIPNode *p6_topicvar(PVIPParserContext *c);
/* the `next` that ends a when / default: it leaves the innermost given or for, a `next` of the program the loop */
static PVIPNode *p6_whennext(PVIPParserContext *c) {
    PVIPNode *n = PVIP_node_new_children(c, PVIP_NODE_NEXT);
    n->line_number |= PVIP_IS_WHEN;
    return n;
}
/* the condition *COND and the body B (a BLOCK, a STATEMENTS or NULL) of if / while EXPR -> PARAMS {..} (KIND 0), with EXPR [-> PARAMS]
 * {..} (1), without (2): the value of EXPR is kept in a variable, the condition tests it, the body starts with the
 * assignment of the parameters or has it as its topic. KIND 3: else -> PARAMS, the value of the last condition. The new body */
static PVIPNode *p6_cond_var;
static PVIPNode *p6_condblock(PVIPParserContext *c, PVIPNode **cond, int kind, PVIPNode *params, PVIPNode *b) {
    PVIPNode *var = p6_cond_var, *st, *p1, *old;
    int i;
    if (kind != 3) {
        var = p6_cond_var = p6_anon_param(c, '$');
        *cond = PVIP_node_new_children2(c, PVIP_NODE_LIST_ASSIGNMENT, PVIP_node_new_children2(c, PVIP_NODE_MY, PVIP_node_new_children(c, PVIP_NODE_NOP), var), *cond);
        if (kind) *cond = PVIP_node_new_children2(c, PVIP_NODE_METHODCALL, *cond, PVIP_node_new_string(c, PVIP_NODE_IDENT, "defined", 7));
        if (kind == 2) *cond = PVIP_node_new_children1(c, PVIP_NODE_NOT, *cond);
    }
    if (!b) b = PVIP_node_new_children(c, PVIP_NODE_STATEMENTS);
    if (b->type == PVIP_NODE_BLOCK) b = b->children.size ? b->children.nodes[0] : PVIP_node_new_children(c, PVIP_NODE_STATEMENTS);
    if (!var) return b;
    if (!params && kind == 2) return b;
    if (!params) { /* with EXPR { .. }: as given EXPR { .. } */
        PVIPNode *g = PVIP_node_new_children2(c, PVIP_NODE_FOR, PVIP_node_new_children1(c, PVIP_NODE_LIST, var), PVIP_node_new_children1(c, PVIP_NODE_BLOCK, b));
        g->line_number |= PVIP_IS_WHEN;
        return PVIP_node_new_children1(c, PVIP_NODE_STATEMENTS, g);
    }
    st = PVIP_node_new_children(c, PVIP_NODE_STATEMENTS);
    p1 = params->children.size == 1 ? params->children.nodes[0] : NULL;
    if (p1 && p1->children.size < 6 && p1->children.nodes[1]->type == PVIP_NODE_VARIABLE)
        PVIP_node_push_child(st, PVIP_node_new_children2(c, PVIP_NODE_LIST_ASSIGNMENT, PVIP_node_new_children2(c, PVIP_NODE_MY, p1->children.nodes[0], p1->children.nodes[1]), var));
    else { /* several parameters, a slurpy, a sub-signature: the parts of the list */
        PVIPNode *lam = PVIP_node_new_children2(c, PVIP_NODE_LAMBDA, params, PVIP_node_new_children1(c, PVIP_NODE_BLOCK, b));
        PVIPNode *args = PVIP_node_new_children1(c, PVIP_NODE_ARGS, PVIP_node_new_children1(c, PVIP_NODE_UNARY_FLATTEN_OBJECT, var));
        PVIPNode *f = p6_anon_param(c, '$');
        PVIP_node_push_child(st, PVIP_node_new_children2(c, PVIP_NODE_LIST_ASSIGNMENT, PVIP_node_new_children2(c, PVIP_NODE_MY, PVIP_node_new_children(c, PVIP_NODE_NOP), f), lam));
        PVIP_node_push_child(st, PVIP_node_new_children2(c, PVIP_NODE_FUNCALL, PVIP_node_new_string(c, PVIP_NODE_IDENT, "p6_callspread", 13),
                                                         PVIP_node_new_children2(c, PVIP_NODE_ARGS, f, var)));
        (void)args;
        return st;
    }
    old = b;
    if (old->type == PVIP_NODE_STATEMENTS) for (i = 0; i < (int)old->children.size; i++) PVIP_node_push_child(st, old->children.nodes[i]);
    else PVIP_node_push_child(st, old);
    return st;
}

/* TEXT as the interpolating string "TEXT": a QTEXT node, p6 code the translator parses (p6_snippet) */
static PVIPNode *p6_qcode(PVIPParserContext *c, const char *s, int n, const char *lit) {
    PVIPString *b = PVIP_string_new();
    PVIPNode *r;
    int i, br = 0;
    PVIP_string_concat(b, "\"", 1);
    for (i = 0; i < n; i++) {
        if (s[i] == '\\' && i + 1 < n && !strchr(lit, '\\')) { PVIP_string_concat(b, s + i++, 2); continue; }
        if (s[i] == '{' && !strchr(lit, '{')) br++;
        if (s[i] == '}' && br) br--;
        if (!br && (s[i] == '"' || (s[i] != '}' && strchr(lit, s[i])))) PVIP_string_concat(b, "\\", 1);
        PVIP_string_concat(b, s + i, 1);
    }
    PVIP_string_concat(b, "\"", 1);
    r = PVIP_node_new_string(c, PVIP_NODE_QTEXT, b->buf, b->len);
    PVIP_string_destroy(b);
    return r;
}
/* the text of a quote without interpolation: \\ and the escaped delimiter lose their backslash (Q: nothing does) */
static PVIPNode *p6_qplain(PVIPParserContext *c, const char *s, int n, char close, int raw) {
    char open = close == '}' ? '{' : close == ']' ? '[' : close == '>' ? '<' : close;
    PVIPNode *r = PVIP_node_new_string(c, PVIP_NODE_STRING, "", 0);
    int i, b = 0;
    for (i = 0; i < n && !raw; i++)
        if (s[i] == '\\' && i + 1 < n && (s[i + 1] == '\\' || s[i + 1] == close || s[i + 1] == open)) {
            r = PVIP_node_append_string(c, r, s + b, i - b);
            b = ++i;
        }
    return PVIP_node_append_string(c, r, s + b, n - b);
}
/* the typographic quotes: KIND 1 as '..', 2 as ".." */
static PVIPNode *p6_qstr(PVIPParserContext *c, const char *s, int n, int kind) {
    int i;
    for (i = 0; i < n; i++) if (s[i] == '\n') c->line_number++;
    if (kind == 1) return p6_qplain(c, s, n, 0, 0);
    for (i = 0; i < n && !strchr("$@%&{\\", s[i]); i++) ;
    return i == n ? PVIP_node_new_string(c, PVIP_NODE_STRING, s, n) : p6_qcode(c, s, n, "");
}
/* the value of a decimal digit of another script (Nd, one UTF-8 character) */
/* the closing character of q〝..〞: the pairs of brackets beyond ASCII (of 3 bytes), any other symbol closes itself */
static char p6_uq_cl[4];
static int p6_uq_open(const char *s) {
    static const char *p = "〈〉《》「」『』【】〔〕〖〗〘〙〚〛〝〞⁅⁆⁽⁾₍₎〈〉❨❩❪❫❬❭❮❯❰❱❲❳❴❵⟅⟆⟦⟧⟨⟩⟪⟫⟬⟭⟮⟯⦃⦄⦅⦆⦇⦈⦉⦊⦋⦌⦑⦒⦓⦔⦕⦖⦗⦘⧘⧙⧚⧛⧼⧽⸢⸣⸤⸥⸦⸧⸨⸩（）［］｛｝｟｠｢｣‘’“”‹›⸂⸃⸄⸅⸉⸊⸌⸍⸜⸝⸠⸡≤≥≪≫≮≯≰≱⊂⊃⊆⊇∈∋⌈⌉⌊⌋";
    size_t i;
    memcpy(p6_uq_cl, s, 3);
    for (i = 0; p[i]; i += 6) if (!memcmp(p + i, s, 3)) { memcpy(p6_uq_cl, p + i + 3, 3); break; }
    return 1;
}
static int p6_uq_at(struct _GREG *G);
static int p6_ndigit(const char *s, int n) {
    static const int z[] = { 0x660, 0x6f0, 0x7c0, 0x966, 0x9e6, 0xa66, 0xae6, 0xb66, 0xbe6, 0xc66, 0xce6, 0xd66, 0xde6, 0xe50, 0xed0, 0xf20, 0x1040, 0x1090, 0x17e0, 0x1810, 0xff10, 0 };
    const unsigned char *u = (const unsigned char *)s;
    int c = n == 2 ? (u[0] & 31) << 6 | (u[1] & 63) : n == 3 ? (u[0] & 15) << 12 | (u[1] & 63) << 6 | (u[2] & 63) : 0, i;
    for (i = 0; z[i]; i++) if (c >= z[i] && c < z[i] + 10) return c - z[i];
    return 10;
}
static PVIPNode *p6_qform(PVIPParserContext *c, PVIPNode *k, PVIPNode *adv, const char *s, int n, char close) {
    static const struct { const char *ln; char sn, ch; } A[] = { { "scalar", 's', '$' }, { "array", 'a', '@' }, { "hash", 'h', '%' },
        { "function", 'f', '&' }, { "closure", 'c', '{' }, { "backslash", 'b', '\\' } };
    char lit[8], *p = adv->pv->buf, *e = p + adv->pv->len;
    int on[6], i, j = 0, qq = k->pv->len > 1 && k->pv->buf[1] == 'q', words = memchr(k->pv->buf, 'w', k->pv->len) != NULL,
        ex = memchr(k->pv->buf, 'x', k->pv->len) != NULL, any = 0, raw = k->pv->buf[0] == 'Q';
    PVIPNode *r;
    for (i = 0; i < 6; i++) on[i] = qq || memchr(k->pv->buf + 1, A[i].sn, k->pv->len - 1) != NULL;
    while (p < e) { /* ":!a :c " */
        int neg = 0, l;
        char *w;
        if (*p != ':') { p++; continue; }
        if (*++p == '!') { neg = 1; p++; }
        for (w = p; p < e && *p != ' ' && *p != '('; p++) ;
        l = (int)(p - w);
        if (l == 2 && !memcmp(w, "qq", 2)) for (i = 0; i < 6; i++) on[i] = 1;
        else if ((l == 1 && *w == 'w') || (l == 2 && !memcmp(w, "ww", 2)) || (l == 5 && !memcmp(w, "words", 5))) words = 1;
        else if (l == 1 && *w == 'x') ex = 1;
        else if (l == 1 && *w == 'q') raw = 0;
        else for (i = 0; i < 6; i++) if ((l == 1 && *w == A[i].sn) || ((int)strlen(A[i].ln) == l && !memcmp(w, A[i].ln, l))) on[i] = !neg;
    }
    for (i = 0; i < n; i++) if (s[i] == '\n') c->line_number++;
    for (i = 0; i < 6; i++) { if (on[i]) any = 1; else lit[j++] = A[i].ch; }
    lit[j] = 0;
    if (words && !any) {
        r = PVIP_node_new_children(c, PVIP_NODE_LIST);
        for (i = 0; i < n; ) {
            for (; i < n && isspace((unsigned char)s[i]); i++) ;
            for (j = i; j < n && !isspace((unsigned char)s[j]); j++) ;
            if (j > i) PVIP_node_push_child(r, PVIP_node_new_string(c, PVIP_NODE_STRING, s + i, j - i));
            i = j;
        }
        r->line_number |= PVIP_PAREN_LIST;
        return r;
    }
    r = any ? p6_qcode(c, s, n, lit) : p6_qplain(c, s, n, close, raw);
    if (words) r = PVIP_node_new_children2(c, PVIP_NODE_METHODCALL, r, PVIP_node_new_string(c, PVIP_NODE_IDENT, "words", 5));
    if (ex) r = PVIP_node_new_children2(c, PVIP_NODE_FUNCALL, PVIP_node_new_string(c, PVIP_NODE_IDENT, "readpipe", 8), PVIP_node_new_children1(c, PVIP_NODE_ARGS, r));
    return r;
}
/* q〝..〞: \〞 is the delimiter itself */
static PVIPNode *p6_uqform(PVIPParserContext *c, PVIPNode *k, PVIPNode *a, PVIPNode *o, const char *s, int n) {
    char *b = malloc((size_t)n + 1);
    int i, m = 0;
    PVIPNode *r;
    p6_uq_open(o->pv->buf);
    for (i = 0; i < n; i++) {
        if (s[i] == '\\' && i + 3 < n && (!memcmp(s + i + 1, p6_uq_cl, 3) || !memcmp(s + i + 1, o->pv->buf, 3))) continue;
        b[m++] = s[i];
    }
    r = p6_qform(c, k, a, b, m, 0);
    free(b);
    return r;
}
/* does N compute something new each time: a call, [..], $x++ */
static int p6_thunky(PVIPNode *n) {
    int i;
    switch (n->type) {
    case PVIP_NODE_FUNCALL: case PVIP_NODE_METHODCALL: case PVIP_NODE_IT_METHODCALL: case PVIP_NODE_POSTINC: case PVIP_NODE_PREINC: case PVIP_NODE_POSTDEC: case PVIP_NODE_PREDEC: case PVIP_NODE_ARRAY: case PVIP_NODE_HASH:
    case PVIP_NODE_DO_EXPR: return 1;
    case PVIP_NODE_LAMBDA: case PVIP_NODE_FUNC: return 0;
    default: break;
    }
    if (PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN) return n->type == PVIP_NODE_IDENT && n->pv->len == 4 && !memcmp(n->pv->buf, "rand", 4);
    for (i = 0; i < (int)n->children.size; i++) if (p6_thunky(n->children.nodes[i])) return 1;
    return 0;
}
static PVIPNode *p6_xxnode(PVIPParserContext *c, PVIPNode *l, PVIPNode *r) {
    int t = p6_thunky(l);
    if (t) { l = PVIP_node_new_children1(c, PVIP_NODE_LAMBDA, PVIP_node_new_children1(c, PVIP_NODE_BLOCK, PVIP_node_new_children1(c, PVIP_NODE_STATEMENTS, l))); l->line_number |= PVIP_OUTER_TOPIC; }
    return PVIP_node_new_children2(c, PVIP_NODE_FUNCALL, PVIP_node_new_string(c, PVIP_NODE_IDENT, t ? "p6_xxt" : "p6_xx", t ? 6 : 5), PVIP_node_new_children2(c, PVIP_NODE_ARGS, l, r));
}
/* the program has an $*OUT or $*ERR of its own: say, print .. look for it (syn/pvip_to_pn.c) */
extern int p6_out_used;
static void p6_dyn_note(const char *s, int n) { if (n == 5 && (!memcmp(s, "$*OUT", 5) || !memcmp(s, "$*ERR", 5))) p6_out_used = 1; }
/* the adverbs of a subscript: one string, or a concatenation with computed ones */
static PVIPNode *p6_advadd(PVIPParserContext *c, PVIPNode *a, PVIPNode *b) {
    if (!a) return b;
    if (a->type == PVIP_NODE_STRING && b->type == PVIP_NODE_STRING) return PVIP_node_append_string(c, a, b->pv->buf, b->pv->len);
    return PVIP_node_new_children2(c, PVIP_NODE_STRING_CONCAT, a, b);
}
static PVIPNode *p6_advdyn(PVIPParserContext *c, PVIPNode *name, PVIPNode *v) {
    if (!v) { v = PVIP_node_new_string(c, PVIP_NODE_VARIABLE, "$", 1); v = PVIP_node_append_string(c, v, name->pv->buf, name->pv->len); }
    return PVIP_node_new_children2(c, PVIP_NODE_FUNCALL, PVIP_node_new_string(c, PVIP_NODE_IDENT, "p6_advv", 7), PVIP_node_new_children2(c, PVIP_NODE_ARGS, name, v));
}
/* (1, 2; 3): a list of lists, a single item is itself */
static PVIPNode *p6_semi_last;
static PVIPNode *p6_semi(PVIPParserContext *c, PVIPNode *a, PVIPNode *b) {
    if (a != p6_semi_last) { if (a->type == PVIP_NODE_LIST) a->line_number |= PVIP_PAREN_LIST; a = PVIP_node_new_children1(c, PVIP_NODE_LIST, a); }
    if (b->type == PVIP_NODE_LIST) b->line_number |= PVIP_PAREN_LIST;
    PVIP_node_push_child(a, b);
    return p6_semi_last = a;
}
/* OBJ[a; b]: p6_multi_at(OBJ, (a, b), ADVERBS, is it {..}) */
static PVIPNode *p6_multinode(PVIPParserContext *c, PVIPNode *o, PVIPNode *dims, PVIPNode *adv, int key) {
    PVIPNode *args = PVIP_node_new_children2(c, PVIP_NODE_ARGS, o, dims);
    PVIP_node_push_child(args, adv ? adv : PVIP_node_new_string(c, PVIP_NODE_STRING, "", 0));
    PVIP_node_push_child(args, PVIP_node_new_children(c, key ? PVIP_NODE_TRUE : PVIP_NODE_FALSE));
    return PVIP_node_new_children2(c, PVIP_NODE_FUNCALL, PVIP_node_new_string(c, PVIP_NODE_IDENT, "p6_multi_at", 11), args);
}
/* EXPR as the closure { EXPR } of the topic */
static PVIPNode *p6_thunk(PVIPParserContext *c, PVIPNode *e) {
    return PVIP_node_new_children1(c, PVIP_NODE_LAMBDA, PVIP_node_new_children1(c, PVIP_NODE_BLOCK, PVIP_node_new_children1(c, PVIP_NODE_STATEMENTS, e)));
}
/* LIST ==> CALL: the list is the last argument of the call; ==> VARIABLE: assigned to it */
static PVIPNode *p6_feed(PVIPParserContext *c, PVIPNode *l, PVIPNode *f) {
    if (f->type == PVIP_NODE_FUNCALL && f->children.size > 1) { PVIP_node_push_child(f->children.nodes[1], l); return f; }
    if (f->type == PVIP_NODE_IDENT) return PVIP_node_new_children2(c, PVIP_NODE_FUNCALL, f, PVIP_node_new_children1(c, PVIP_NODE_ARGS, l));
    if (f->type == PVIP_NODE_MY || f->type == PVIP_NODE_VARIABLE) return PVIP_node_new_children2(c, PVIP_NODE_LIST_ASSIGNMENT, f, l);
    return PVIP_node_new_children2(c, PVIP_NODE_FUNCALL, f, PVIP_node_new_children1(c, PVIP_NODE_ARGS, l));
}
/* the digits of a number without their _ (in place) */
static char *p6_no_(char *s) {
    char *d = s, *p;
    for (p = s; *p; p++) if (*p != '_') *d++ = *p;
    *d = 0;
    return s;
}
static int p6_baddigit(const char *s, int n, int base) {
    int i;
    for (i = 0; i < n; i++) if (s[i] != '_' && (isdigit((unsigned char)s[i]) ? s[i] - '0' : tolower((unsigned char)s[i]) - 'a' + 10) >= base) return 1;
    return 0;
}
/* the first placeholder $^x of a block as its parameter ({ .. $^x .. } with EXPR), or NULL */
static PVIPNode *p6_find_ph(PVIPNode *n) {
    int i;
    PVIPNode *r;
    if (n->type == PVIP_NODE_TW_A) return n;
    if (n->type == PVIP_NODE_VARIABLE) return n->pv && n->pv->len > 2 && n->pv->buf[1] == '^' ? n : NULL;
    if (PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN || n->type == PVIP_NODE_LAMBDA) return NULL;
    for (i = 0; i < (int)n->children.size; i++) if ((r = p6_find_ph(n->children.nodes[i]))) return r;
    return NULL;
}
static PVIPNode *p6_plparam(PVIPParserContext *c, PVIPNode *b) {
    PVIPNode *v = p6_find_ph(b);
    char nm[64];
    if (!v) return NULL;
    v = v->type == PVIP_NODE_TW_A ? PVIP_node_new_string(c, PVIP_NODE_VARIABLE, "a", 1) : PVIP_node_new_string(c, PVIP_NODE_VARIABLE, nm, snprintf(nm, sizeof nm, "$%.*s", (int)v->pv->len - 2, v->pv->buf + 2));
    return PVIP_node_new_children1(c, PVIP_NODE_PARAMS, PVIP_node_new_children4(c, PVIP_NODE_PARAM, PVIP_node_new_children(c, PVIP_NODE_NOP), v,
                                   PVIP_node_new_children(c, PVIP_NODE_NOP), PVIP_node_new_int(c, PVIP_NODE_INT, 0)));
}
/* f o g */
static PVIPNode *p6_composer(PVIPParserContext *c) {
    static const char oc[] = "-> $__of, $__og { -> |c { $__of($__og(|c)) } }";
    return PVIP_node_new_string(c, PVIP_NODE_QTEXT, oc, sizeof oc - 1);
}
/* «a $b c»: the words, with interpolation */
static PVIPNode *p6_qwords(PVIPParserContext *c, const char *s, int n) {
    int i, q = 0;
    for (i = 0; i < n; i++) if (strchr("$@{", s[i])) q = 1;
    return p6_qform(c, PVIP_node_new_string(c, PVIP_NODE_STRING, q ? "qqw" : "qw", q ? 3 : 2), PVIP_node_new_string(c, PVIP_NODE_STRING, "", 0), s, n, 0);
}
/* the operator of a user infix node `infix:<op>`, with the \\ of a triangle reduce */
static PVIPNode *p6_uopname(PVIPParserContext *c, PVIPNode *op, int tri) {
    char b[96];
    int n = snprintf(b, sizeof b, "%s%.*s", tri ? "\\" : "", (int)op->pv->len - 8, op->pv->buf + 7);
    return PVIP_node_new_string(c, PVIP_NODE_STRING, b, n);
}
static char p6_pod_name[64];
static int p6_pod_mark(const char *s) { snprintf(p6_pod_name, sizeof p6_pod_name, "%s", s); return 1; }
/* sub f(--> 2) {..}: the value of the sub is 2 */
static PVIPNode *p6_retlit(PVIPParserContext *c, PVIPNode *b, PVIPNode *rt) {
    if (!rt || rt->type == PVIP_NODE_IDENT || b->type != PVIP_NODE_BLOCK) return b;
    if (!b->children.size) PVIP_node_push_child(b, PVIP_node_new_children(c, PVIP_NODE_STATEMENTS));
    if (b->children.nodes[0]->type == PVIP_NODE_STATEMENTS) PVIP_node_push_child(b->children.nodes[0], rt);
    return b;
}
/* A before B, A after B: (A cmp B) == WANT, negated for !before */
static PVIPNode *p6_cmpis(PVIPParserContext *c, PVIPNode *a, PVIPNode *b, int want, int neg) {
    PVIPNode *l = a->type == PVIP_NODE_CHAIN && a->children.size == 1 ? a->children.nodes[0] : a;
    return PVIP_node_new_children2(c, PVIP_NODE_CHAIN, PVIP_node_new_children2(c, PVIP_NODE_CMP, l, b),
             PVIP_node_new_children1(c, neg ? PVIP_NODE_NE : PVIP_NODE_EQ, PVIP_node_new_int(c, PVIP_NODE_INT, want)));
}

/* A (|) B: p6_setop("(|)", (A, B)); A (^) B (^) C is one call of three operands */
static PVIPNode *p6_setnode(PVIPParserContext *c, PVIPNode *op, PVIPNode *a, PVIPNode *b) {
    PVIPNode *l = a->type == PVIP_NODE_CHAIN && a->children.size == 1 ? a->children.nodes[0] : a;
    if (l->type == PVIP_NODE_FUNCALL && l->children.nodes[0]->pv && l->children.nodes[0]->pv->len == 8 && !memcmp(l->children.nodes[0]->pv->buf, "p6_setop", 8)) {
        PVIPNode *as = l->children.nodes[1];
        if (as->children.nodes[0]->pv->len == op->pv->len && !memcmp(as->children.nodes[0]->pv->buf, op->pv->buf, op->pv->len)) { PVIP_node_push_child(as->children.nodes[1], b); return l; }
    }
    return PVIP_node_new_children2(c, PVIP_NODE_FUNCALL, PVIP_node_new_string(c, PVIP_NODE_IDENT, "p6_setop", 8),
             PVIP_node_new_children2(c, PVIP_NODE_ARGS, op, PVIP_node_new_children2(c, PVIP_NODE_LIST, l, b)));
}

/* A routine body is always a block: `sub f { a => 1 }` returns a Pair, never a hash (the block rule
 * guesses a hash for `{ pairs }`, right for a bare term only). A routine compiled from a HASH node
 * crashed the compiler (S02-literals/pairs.t). */
/* next / last / redo that belong to the code N itself (not to a loop or closure in it, not the next of a `when`) */
static int p6_has_loopctl(PVIPNode *n) {
    int i, k;
    if (PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN) return 0;
    switch (n->type) {
    case PVIP_NODE_NEXT: case PVIP_NODE_LAST: case PVIP_NODE_REDO: return 1;
    case PVIP_NODE_LAMBDA: case PVIP_NODE_FUNC: case PVIP_NODE_WHILE: case PVIP_NODE_UNTIL: case PVIP_NODE_LOOP: return 0;
    case PVIP_NODE_FOR: if (!(n->line_number & PVIP_IS_WHEN)) return 0; break;
    default: break;
    }
    k = n->children.size;
    if (n->type == PVIP_NODE_STATEMENTS && k == 2 && n->children.nodes[0]->type == PVIP_NODE_BLOCK
        && n->children.nodes[1]->type == PVIP_NODE_NEXT) k = 1; /* the body of a when / default */
    for (i = 0; i < k; i++) if (p6_has_loopctl(n->children.nodes[i])) return 1;
    return 0;
}

/* the block of a sub, method, closure or `do`: a `when E {A}; REST` in it is `if $_ ~~ E {A} else {REST}`, so that it
 * leaves the block with the value of A (elsewhere a `when` ends with a `next` of its for or given loop), and a last
 * statement `given X {B}` is `my $_ = X; B`. */
static void p6_tailwhen(PVIPParserContext *c, PVIPNode *b) {
    PVIPNode *st, *s, *rest, *last;
    int i, j, n;
    if (b->type != PVIP_NODE_BLOCK || b->children.size != 1) return;
    st = b->children.nodes[0];
    if (st->type != PVIP_NODE_STATEMENTS) return;
    for (i = 0; i < (int)st->children.size; i++) {
        s = st->children.nodes[i];
        if (s->type == PVIP_NODE_IF && !(s->line_number & PVIP_IS_WHEN) && i == (int)st->children.size - 1) { /* with X {..}: the topic is set as for given */
            for (j = 1; j < (int)s->children.size; j++) {
                PVIPNode *bd = s->children.nodes[j];
                if (bd->type == PVIP_NODE_ELSIF) bd = bd->children.nodes[1];
                else if (bd->type == PVIP_NODE_ELSE) bd = bd->children.nodes[0];
                if (bd->type == PVIP_NODE_STATEMENTS && bd->children.size == 1 && bd->children.nodes[0]->type == PVIP_NODE_FOR)
                    p6_tailwhen(c, PVIP_node_new_children1(c, PVIP_NODE_BLOCK, bd));
            }
            return;
        }
        if (!(s->line_number & PVIP_IS_WHEN) || PVIP_node_category(s->type) != PVIP_CATEGORY_CHILDREN) continue;
        n = st->children.size;
        if (s->type == PVIP_NODE_IF && s->children.size == 2) {
            last = s->children.nodes[1];                    /* STATEMENTS(BLOCK, NEXT) */
            p6_tailwhen(c, last->children.nodes[0]);
            last->children.size = 1;
            s->line_number &= ~PVIP_IS_WHEN;
            rest = PVIP_node_new_children(c, PVIP_NODE_STATEMENTS);
            for (j = i + 1; j < n; j++) if (st->children.nodes[j]->type != PVIP_NODE_NOP) PVIP_node_push_child(rest, st->children.nodes[j]);
            if (rest->children.size) {
                PVIPNode *rb = PVIP_node_new_children1(c, PVIP_NODE_BLOCK, rest);
                p6_tailwhen(c, rb);
                PVIP_node_push_child(s, PVIP_node_new_children1(c, PVIP_NODE_ELSE, rest));
            }
            st->children.size = i + 1;
            return;
        }
        if (s->type == PVIP_NODE_STATEMENTS && s->children.size == 2) { /* default: what follows it is never run */
            p6_tailwhen(c, s->children.nodes[0]);
            s->children.size = 1;
            s->line_number &= ~PVIP_IS_WHEN;
            st->children.size = i + 1;
            return;
        }
        if (s->type == PVIP_NODE_FOR) {
            PVIPNode *gb = s->children.nodes[1], *gs, *as;
            for (j = i + 1; j < n; j++) if (st->children.nodes[j]->type != PVIP_NODE_NOP) break;
            if (j < n || gb->type != PVIP_NODE_BLOCK || gb->children.size != 1
                || gb->children.nodes[0]->type != PVIP_NODE_STATEMENTS || p6_has_loopctl(gb)) continue;
            gs = gb->children.nodes[0];
            as = PVIP_node_new_children2(c, PVIP_NODE_LIST_ASSIGNMENT,
                   PVIP_node_new_children2(c, PVIP_NODE_MY, PVIP_node_new_children(c, PVIP_NODE_NOP),
                                           PVIP_node_new_string(c, PVIP_NODE_VARIABLE, "$_", 2)),
                   s->children.nodes[0]->children.nodes[0]);
            st->children.nodes[i] = as;
            st->children.size = i + 1;
            for (j = 0; j < (int)gs->children.size; j++) PVIP_node_push_child(st, gs->children.nodes[j]);
        }
    }
}

/* do STMT / (STMT) as a value: the statement as the body of a closure, a for loop as SRC.map(BLOCK) */
static PVIPNode *p6_do_stmt(PVIPParserContext *c, PVIPNode *s) {
    PVIPNode *b;
    if (s->type == PVIP_NODE_FOR && !(s->line_number & PVIP_IS_WHEN)) {
        b = s->children.nodes[1];
        if (b->type != PVIP_NODE_LAMBDA) b = PVIP_node_new_children1(c, PVIP_NODE_LAMBDA, b);
        return PVIP_node_new_children3(c, PVIP_NODE_METHODCALL, s->children.nodes[0], PVIP_node_new_string(c, PVIP_NODE_IDENT, "map", 3),
                                       PVIP_node_new_children1(c, PVIP_NODE_ARGS, b));
    }
    b = PVIP_node_new_children1(c, PVIP_NODE_BLOCK, PVIP_node_new_children1(c, PVIP_NODE_STATEMENTS, s));
    p6_tailwhen(c, b);
    return PVIP_node_new_children1(c, PVIP_NODE_DO_EXPR, b);
}

static PVIPNode *p6_body(PVIPParserContext *c, PVIPNode *b) {
    if (b->type != PVIP_NODE_HASH) { p6_tailwhen(c, b); return b; }
    PVIP_node_change_type(b, PVIP_NODE_STATEMENTS);
    return PVIP_node_new_children1(c, PVIP_NODE_BLOCK, b);
}

/* "a{ f(",") }b": the actions of a string inside an interpolated closure replace the literal being
 * built (G->data.literal_str); the closure saves and restores it */
static PVIPNode *p6_lit_stack[64];
static int p6_lit_sp;
static void p6_lit_push(PVIPNode *s) { if (p6_lit_sp < 64) p6_lit_stack[p6_lit_sp] = s; p6_lit_sp++; }
static PVIPNode *p6_lit_pop(void) { p6_lit_sp--; return p6_lit_sp < 64 ? p6_lit_stack[p6_lit_sp] : NULL; }

/* method m($s: ..) / m(Foo $s: ..): the invocant parameter (marked PVIP_FUNC_ATTR_INVOCANT by `params`)
 * leaves the signature and the body starts with `my $s = self` */
static PVIPNode *p6_invocant(PVIPParserContext *c, PVIPNode *params, PVIPNode *blk) {
    PVIPNode *p, *var, *st, *stmts;
    int i;
    if (!params || params->type != PVIP_NODE_PARAMS || params->children.size == 0) return blk;
    p = params->children.nodes[0];
    if (p->type != PVIP_NODE_PARAM || p->children.size < 4 || !(p->children.nodes[3]->iv & PVIP_FUNC_ATTR_INVOCANT)) return blk;
    var = p->children.nodes[1];
    for (i = 1; i < (int)params->children.size; i++) params->children.nodes[i - 1] = params->children.nodes[i];
    params->children.size--;
    if (blk->type != PVIP_NODE_BLOCK) return blk;
    st = PVIP_node_new_children2(c, PVIP_NODE_LIST_ASSIGNMENT,
           PVIP_node_new_children2(c, PVIP_NODE_MY, PVIP_node_new_children(c, PVIP_NODE_NOP), var),
           PVIP_node_new_string(c, PVIP_NODE_IDENT, "self", 4));
    if (blk->children.size == 0) {
        stmts = PVIP_node_new_children(c, PVIP_NODE_STATEMENTS);
        PVIP_node_push_child(stmts, st);
        PVIP_node_push_child(blk, stmts);
        return blk;
    }
    stmts = blk->children.nodes[0];
    PVIP_node_push_child(stmts, st);
    for (i = (int)stmts->children.size - 1; i > 0; i--) stmts->children.nodes[i] = stmts->children.nodes[i - 1];
    stmts->children.nodes[0] = st;
    return blk;
}

/* the traits of a sub (`is export(:tag)`, `is native(..)`, `is symbol(..)`): a LIST of PAIR(name, args or NOP),
 * the 6th child of the FUNC node. Its 3rd child stays the EXPORT node (the tags as its child) or NOP. */
/* x.&f(args): f(x, args); f is a name, a block or an expression */
static PVIPNode *p6_ampcall(PVIPParserContext *c, PVIPNode *recv, PVIPNode *f, PVIPNode *args) {
  PVIPNode *a = PVIP_node_new_children1(c, PVIP_NODE_ARGS, recv);
  int i;
  if (args && args->type == PVIP_NODE_ARGS)
    for (i = 0; i < (int)args->children.size; i++) PVIP_node_push_child(a, args->children.nodes[i]);
  return PVIP_node_new_children2(c, PVIP_NODE_FUNCALL, f, a);
}
static PVIPNode *p6_topicvar(PVIPParserContext *c) { return PVIP_node_new_string(c, PVIP_NODE_VARIABLE, "$_", 2); }
/* a hyper postfix or prefix: p6_hymap(LIST, { CALL }, NODAL), CALL is an expression of the topic. A nodal method is called on the
 * elements of the list, any other one on the elements of nested lists too */
static int p6_is_nodal(PVIPNode *call) {
  static const char *t[] = { "ASSIGN-KEY", "ASSIGN-POS", "AT-KEY", "AT-POS", "Array", "BIND-KEY", "BIND-POS", "Bag", "BagHash", "DELETE-KEY", "DELETE-POS", "EXISTS-KEY", "EXISTS-POS", "FLATTENABLE_HASH", "FLATTENABLE_LIST", "HYPER", "Hash", "List",
    "Mix", "MixHash", "Seq", "Set", "SetHash", "Slip", "Supply", "all", "antipairs", "any", "append", "batch", "bounds", "cache", "categorize", "categorize-list", "classify", "classify-list", "combinations", "deepmap", "duckmap", "eager",
    "elems", "end", "first", "flat", "flatmap", "fmt", "grep", "hash", "head", "invert", "is-lazy", "item", "iterator", "join", "keys", "kv", "list", "map", "max", "maxpairs", "min", "minmax", "minpairs", "nodemap", "none", "one", "pairs", "pairup",
    "permutations", "pick", "pop", "prepend", "produce", "push", "race", "reduce", "repeated", "reverse", "roll", "rotate", "rotor", "shift", "skip", "snip", "snitch", "sort", "splice", "squish", "sum", "tail", "total", "tree", "unique", "unshift", "values", NULL };
  PVIPNode *m;
  int k;
  if (call->type == PVIP_NODE_ATPOS || call->type == PVIP_NODE_ATKEY) return 1;
  if (call->type == PVIP_NODE_FUNCALL) {
    m = call->children.nodes[0];
    if (m->type == PVIP_NODE_VARIABLE || (m->type == PVIP_NODE_IDENT && m->pv && m->pv->len == 11 && !memcmp(m->pv->buf, "p6_multi_at", 11))) return 1;
    if (m->type != PVIP_NODE_IDENT || !m->pv) return 0;
  } else if ((call->type != PVIP_NODE_METHODCALL && call->type != PVIP_NODE_SAFE_METHODCALL) || call->children.size < 2) return 0;
  else m = call->children.nodes[1];
  if (PVIP_node_category(m->type) != PVIP_CATEGORY_STRING || !m->pv) return 0;
  for (k = 0; t[k]; k++) if (strlen(t[k]) == m->pv->len && !memcmp(t[k], m->pv->buf, m->pv->len)) return 1;
  return 0;
}
static PVIPNode *p6_hypermap(PVIPParserContext *c, PVIPNode *list, PVIPNode *call) {
  PVIPNode *blk = PVIP_node_new_children1(c, PVIP_NODE_BLOCK, PVIP_node_new_children1(c, PVIP_NODE_STATEMENTS, call));
  PVIPNode *lam = PVIP_node_new_children1(c, PVIP_NODE_LAMBDA, blk);
  return PVIP_node_new_children2(c, PVIP_NODE_FUNCALL, PVIP_node_new_string(c, PVIP_NODE_IDENT, "p6_hymap", 8),
                                 PVIP_node_new_children3(c, PVIP_NODE_ARGS, list, lam, PVIP_node_new_int(c, PVIP_NODE_INT, p6_is_nodal(call))));
}

/* a .= m(args): a = a.m(args); `my T $x .= new(..)` is `my T $x = T.new(..)`. rhs is the method name or the call
 * FUNCALL(name, args). */
static PVIPNode *p6_lil; /* the left operand of list_infix_rest */
static PVIPNode *p6_dotassign(PVIPParserContext *c, PVIPNode *a, PVIPNode *rhs) {
  PVIPNode *recv = a, *name = rhs, *args = NULL, *call;
  int my = a->type == PVIP_NODE_MY;
  if (my && a->children.size == 2 && a->children.nodes[0]->type != PVIP_NODE_NOP) recv = a->children.nodes[0];
  else if (my && a->children.size == 2) recv = a->children.nodes[1];
  if (rhs->type == PVIP_NODE_FUNCALL && rhs->children.size == 2) { name = rhs->children.nodes[0]; args = rhs->children.nodes[1]; }
  else if (rhs->type != PVIP_NODE_IDENT) return NULL;
  call = args ? PVIP_node_new_children3(c, PVIP_NODE_METHODCALL, recv, name, args)
              : PVIP_node_new_children2(c, PVIP_NODE_METHODCALL, recv, name);
  if (a->type == PVIP_NODE_METHODCALL && a->children.nodes[1]->pv && a->children.nodes[1]->pv->len == 3 && !memcmp(a->children.nodes[1]->pv->buf, "new", 3))
    return call; /* Foo.new.=bar: no variable to store into */
  return PVIP_node_new_children2(c, my ? PVIP_NODE_LIST_ASSIGNMENT : PVIP_NODE_INPLACE_EXPR, a, call);
}

static PVIPNode *p6_trait_export(PVIPParserContext *c, PVIPNode *traits) {
    int i;
    for (i = 0; traits && i < (int)traits->children.size; i++) {
        PVIPNode *t = traits->children.nodes[i], *n = t->children.nodes[0];
        if (n->pv && n->pv->len == 6 && !memcmp(n->pv->buf, "export", 6)) {
            PVIPNode *e = PVIP_node_new_children(c, PVIP_NODE_EXPORT);
            if (t->children.nodes[1]->type != PVIP_NODE_NOP) PVIP_node_push_child(e, t->children.nodes[1]);
            return e;
        }
    }
    return PVIP_node_new_children(c, PVIP_NODE_NOP);
}

/* the integer of superscript digits (UTF-8) */
static int p6_supint(const char *t, int len) {
    int e = 0, i, neg = 0;
    for (i = 0; i + 1 < len; ) {
        unsigned char c1 = (unsigned char)t[i], c2 = (unsigned char)t[i + 1];
        if (c1 == 0xc2) { e = e * 10 + (c2 == 0xb9 ? 1 : c2 - 0xb0); i += 2; } /* 1 2 3 */
        else { c2 = i + 2 < len ? (unsigned char)t[i + 2] : 0xb0; if (c2 == 0xbb) neg = 1; else e = e * 10 + (c2 - 0xb0); i += 3; }
    }
    return neg ? -e : e;
}
static int p6_node_topic(PVIPNode *n) {
    int i;
    if (n->type == PVIP_NODE_IT_METHODCALL) return 1;
    if (PVIP_node_category(n->type) == PVIP_CATEGORY_STRING)
        return n->type == PVIP_NODE_VARIABLE && n->pv && ((n->pv->len == 2 && !memcmp(n->pv->buf, "$_", 2)) || (n->pv->len > 2 && n->pv->buf[1] == '^'));
    if (PVIP_node_category(n->type) != PVIP_CATEGORY_CHILDREN || n->type == PVIP_NODE_LAMBDA || n->type == PVIP_NODE_FUNC) return 0;
    for (i = 0; i < (int)n->children.size; i++) if (p6_node_topic(n->children.nodes[i])) return 1;
    return 0;
}
/* the value behind `where`: an expression of the topic (.is-prime, $_ > 3) is the code { EXPR } */
static PVIPNode *p6_wherecode(PVIPParserContext *c, PVIPNode *w) {
    if (!p6_node_topic(w)) return w;
    return PVIP_node_new_children1(c, PVIP_NODE_LAMBDA, PVIP_node_new_children1(c, PVIP_NODE_BLOCK, PVIP_node_new_children1(c, PVIP_NODE_STATEMENTS, w)));
}

static int p6_has_emb; /* the has statement being parsed is a HAS (the actions run in source order) */

/* &cb (int32, Str --> num64): a callback parameter, its type is the text "&(int32,Str-->num64)" */
static PVIPNode *p6_cb_type(PVIPParserContext *c, PVIPNode *params, PVIPNode *ret) {
    PVIPNode *t = PVIP_node_new_string(c, PVIP_NODE_IDENT, "&(", 2);
    int i;
    for (i = 0; params && params->type == PVIP_NODE_PARAMS && i < (int)params->children.size; i++) {
        PVIPNode *p = params->children.nodes[i], *ty = p->children.size > 0 ? p->children.nodes[0] : NULL;
        if (i) PVIP_string_concat(t->pv, ",", 1);
        if (ty && PVIP_node_category(ty->type) == PVIP_CATEGORY_STRING && ty->pv) PVIP_string_concat(t->pv, ty->pv->buf, ty->pv->len);
        else PVIP_string_concat(t->pv, "Mu", 2);
    }
    if (ret && PVIP_node_category(ret->type) == PVIP_CATEGORY_STRING && ret->pv) {
        PVIP_string_concat(t->pv, "-->", 3);
        PVIP_string_concat(t->pv, ret->pv->buf, ret->pv->len);
    }
    PVIP_string_concat(t->pv, ")", 1);
    return t;
}

/* sub f(int32, Str): a parameter with a type and no name gets one */
static int p6_anon_n;
PVIPNode *p6_anon_param(PVIPParserContext *c, char sigil) {
    char b[32];
    int n = snprintf(b, sizeof b, "%c__anon%d", sigil, p6_anon_n++);
    return PVIP_node_new_string(c, PVIP_NODE_VARIABLE, b, n);
}

/* a parameter V with the sub-signature SS (`$p ($a, :$b)`, `[$x, *@y]`) or `:key($k)`: the named parameter $key whose value is
 * bound to $k. The 6th child of the PARAM: a PARAMS node or the variable */
static PVIPNode *p6_param_ss(PVIPParserContext *c, PVIPNode *p, PVIPNode *ss) {
    PVIPNode *v = p->children.nodes[1];
    if (v->type == PVIP_NODE_PAIR && v->children.size == 2 && v->children.nodes[0]->type == PVIP_NODE_STRING && v->children.nodes[0]->pv
        && v->children.nodes[1]->type == PVIP_NODE_VARIABLE && v->children.nodes[1]->pv) {
        PVIPString *k = v->children.nodes[0]->pv, *n = v->children.nodes[1]->pv;
        size_t o = 0;
        while (o + 1 < n->len && strchr("$@%&", n->buf[o])) o++;
        while (o + 1 < n->len && strchr(".!*?^", n->buf[o])) o++;
        if (!(n->len - o == k->len && !memcmp(n->buf + o, k->buf, k->len))) {
            PVIPNode *slot = PVIP_node_new_string(c, PVIP_NODE_VARIABLE, "$", 1);
            PVIP_string_concat(slot->pv, k->buf, k->len);
            if (!ss) ss = v->children.nodes[1];
            v->children.nodes[1] = slot;
        }
    }
    if (ss) {
        if (p->children.size < 5) PVIP_node_push_child(p, PVIP_node_new_children(c, PVIP_NODE_NOP));
        PVIP_node_push_child(p, ss);
    }
    return p;
}

/* sub NAME(params --> T) is traits { .. }: FUNC (name, params, export trait, block, return type, traits) */
static PVIPNode *p6_func(PVIPParserContext *c, PVIPNode *i, PVIPNode *p, PVIPNode *rt, PVIPNode *tr, PVIPNode *b) {
    PVIPNode *f;
    b = p6_retlit(c, b, rt);
    if (rt && rt->type != PVIP_NODE_IDENT) rt = NULL;
    f = PVIP_node_new_children4(c, PVIP_NODE_FUNC, i, p ? p : PVIP_node_new_children(c, PVIP_NODE_PARAMS),
                                          p6_trait_export(c, tr), b);
    PVIP_node_push_child(f, rt ? rt : PVIP_node_new_children(c, PVIP_NODE_NOP)); /* 5th child: the return type */
    PVIP_node_push_child(f, tr);                                                  /* 6th child: the traits */
    return f;
}

static char PVIP_input(char *buf, YY_XTYPE D) {
    if (D.is_string) {
        if (D.str->len == D.str->pos) {
            return 0;
        } else {
            *buf = D.str->buf[D.str->pos];
            D.str->pos = D.str->pos+1;
            return 1;
        }
    } else {
        char c = fgetc(D.fp);
        *buf = c;
        return (c==EOF) ? 0 : 1;
    }
}

#define YY_INPUT(buf, result, max_size)		\
    result = PVIP_input(buf, G->data);

/* Append string to current string literal */
#define APPEND_S(s, l) \
    G->data.literal_str=PVIP_node_append_string(PARSER, G->data.literal_str, (s), (l))

/* Append node to current string literal */
#define APPEND_N(e) \
    G->data.literal_str=PVIP_node_append_string_node(PARSER, G->data.literal_str, e)

/* Append dec number to current string literal */
#define APPEND_DEC(s,l) \
    G->data.literal_str=PVIP_node_append_string_from_dec(PARSER, G->data.literal_str, yytext, yyleng)

/* Append hex number to current string literal */
#define APPEND_HEX(s,l) \
    G->data.literal_str=PVIP_node_append_string_from_hex(PARSER, G->data.literal_str, yytext, yyleng)

/* Append oct number to current string literal */
#define APPEND_OCT(s,l) \
    G->data.literal_str=PVIP_node_append_string_from_oct(PARSER, G->data.literal_str, yytext, yyleng)


%}

comp_init = BOM? ( [ \t]* pod )? e:statementlist - end-of-file {
    $$ = (G->data.root = e);
}
    | BOM? pod? ws* end-of-file { $$ = (G->data.root = PVIP_node_new_children(&(G->data), PVIP_NODE_NOP)); }

BOM='\357' '\273' '\277'

statementlist =
    (
        s1:statement {
            $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_STATEMENTS);
            PVIP_node_push_child($$, s1);
            s1 = $$;
        }
        (
            - s2:statement {
                PVIP_node_push_child(s1, s2);
                $$=s1;
            }
        )* eat_terminator?
    )
    | ws+ { $$=NOP(); }

# TODO
statement =
        - (
              while_stmt
            | loop_stmt
            | labeled_loop
            | use_stmt
            | enum_stmt
            | s:subset - eat_terminator { $$ = s; }
            | if_stmt
            | for_stmt
            | given_stmt
            | when_stmt
            | catch_stmt
            | unless_stmt
            | constant_stmt
            | unit_stmt
            | module_stmt
            | grammar_stmt
            | multi_method_stmt
            | package_stmt
            | has_stmt
            | '...' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_STUB); }
            | 'proto' ws+ f:funcdef - ';'* { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_NOP, f); } # the merged dispatcher of the multi candidates is the proto
            | 'proto' ws+ f:funcdef_nosub - ';'* { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_NOP, f); }
            | 'only' ws+ f:funcdef - ';'* { $$ = f; }
            | regex_decl
            | funcdef - ';'*
            | bl:block modsp 'if' - c:expr - eat_terminator { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_IF, c, bl); } # { .. } if COND;
            | bl:block modsp 'with' ![-a-zA-Z0-9_] - c:expr - eat_terminator { bl = p6_condblock(&(G->data), &c, 1, p6_plparam(&(G->data), bl), bl); $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_IF, c, bl); }
            | bl:block modsp 'without' ![-a-zA-Z0-9_] - c:expr - eat_terminator { bl = p6_condblock(&(G->data), &c, 2, NULL, bl); $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_IF, c, bl); }
            | bl:block modsp 'for' ![-a-zA-Z0-9_] - c:expr - eat_terminator { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FOR, c, bl); }
            | bl:block modsp 'given' ![-a-zA-Z0-9_] - c:expr - eat_terminator { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FOR, PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, c), bl); $$->line_number |= PVIP_IS_WHEN; }
            | bl:block modsp 'while' ![-a-zA-Z0-9_] - c:expr - eat_terminator { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_WHILE, c, bl); }
            | bl:block modsp 'until' ![-a-zA-Z0-9_] - c:expr - eat_terminator { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_UNTIL, c, bl); }
            | bl:block modsp 'unless' - c:expr - eat_terminator { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_UNLESS, c, bl); }
            | !'{{{' bl:block { p6_tailwhen(&(G->data), bl); $$ = bl; } ';'*   # a when in a bare block leaves that block
            | control_stmt
            | 'import' ws* '(' - m:module_stmt - ')' - eat_terminator { $$ = m; }   # import (module B { .. });
            | 'END' - b:block { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_END, b) }
            | 'BEGIN' - b:block { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_BEGIN, b) }
            | 'BEGIN' ws+ !'{' e:expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_BEGIN, PVIP_node_new_children1(&(G->data), PVIP_NODE_BLOCK, PVIP_node_new_children1(&(G->data), PVIP_NODE_STATEMENTS, e))); }
            | 'KEEP' ![-a-zA-Z0-9_] - e:expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_KEEP, e); }
            | 'UNDO' ![-a-zA-Z0-9_] - e:expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_UNDO, e); }
            | b:normal_or_postfix_stmt { $$ = b; }
            | ';'+ {
                $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_NOP);
            }
          )

normal_or_postfix_stmt =
    n:normal_stmt (
          ( modsp 'if' - cond_if:expr modsp 'for' ![-a-zA-Z0-9_] - cond_for:expr - eat_terminator ) {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FOR, cond_for, PVIP_node_new_children2(&(G->data), PVIP_NODE_IF, cond_if, n)); }
        | ( modsp 'if' - cond_if:expr - eat_terminator ) { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_IF, cond_if, n); }
        | ( modsp 'unless' - cond_unless:expr - eat_terminator ) { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_UNLESS, cond_unless, n); }
        | ( modsp 'for' - cond_for:expr - eat_terminator ) { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FOR, cond_for, n); }
        # STMT given EXPR: STMT with EXPR as $_ (a loop over the one value)
        | ( modsp 'given' ![-a-zA-Z0-9_] - cond_for:expr - eat_terminator ) {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FOR, PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, cond_for), n); }
        # STMT with EXPR / STMT without EXPR: STMT with $_ = EXPR, only when EXPR is defined / undefined
        | ( modsp 'with' ![-a-zA-Z0-9_] - cond_for:expr - eat_terminator ) {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FOR, PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL,
                   PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_with_list", 12),
                   PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, cond_for)), n); }
        | ( modsp 'without' ![-a-zA-Z0-9_] - cond_for:expr - eat_terminator ) {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FOR, PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL,
                   PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_without_list", 15),
                   PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, cond_for)), n); }
        | ( modsp 'while' - cond_for:expr - eat_terminator ) { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_WHILE, cond_for, n); }
        | ( modsp 'until' - cond_for:expr - eat_terminator ) { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_UNTIL, cond_for, n); }
        | ( - eat_terminator ) { $$=n; }
    )

# the space before a statement modifier; it may be a line break, except after a closing brace
# (`}` at the end of a line ends the statement, a next line `if ..` is a new statement)
modsp = ' '+ | &{ p6_not_after_brace(G) } [ \t]* '\n' [ \t\n]*

package_stmt =
    'package' ws+ pkg:pkg_name - blk:block {
        $$ = CHILDREN2(PVIP_NODE_PACKAGE, pkg, blk);
    }

# subset NAME [of TYPE] [where VALUE], my TYPE subset NAME ..
subset =
    { t=NULL; w=NULL; } ( ( 'my' | 'our' ) ws+ ( !'subset' t:ident ws+ )? )? 'subset' ws+ i:ident ( - '(' [^)]* ')' )?
    ( ws+ 'of' ws+ t:ident ( '(' [^)]* ')' | '[' [^\]]* ']' )? )? tr:sub_traits
    ( - 'where' ![-A-Za-z0-9_] - w:item_assignment_expr )? {
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_SUBSET, i, MAYBE(t), w ? p6_wherecode(&(G->data), w) : NOP(), p6_trait_export(&(G->data), tr));
    }

enum_stmt =
    'my' ws+ ( !'enum' t:ident ws+ )? e:enum { if (0) $$ = t; $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_MY, e); }
    | 'our' ws+ e:enum { $$ = e; }
    | enum

# next, last LABEL, redo; also in an expression ($x or next)
loopctl =
    ( 'last' ![-A-Za-z0-9_] { a = PVIP_node_new_children(&(G->data), PVIP_NODE_LAST); }
    | 'next' ![-A-Za-z0-9_] { a = PVIP_node_new_children(&(G->data), PVIP_NODE_NEXT); }
    | 'redo' ![-A-Za-z0-9_] { a = PVIP_node_new_children(&(G->data), PVIP_NODE_REDO); } )
    !( - '=>' ) ( ' '+ b:loop_name ![-a-zA-Z0-9_(:.] { PVIP_node_push_child(a, b); } )? { $$ = a; }
    | &{0} a:loop_name
loop_name = < [A-Z] [A-Z0-9_]* > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, yytext, yyleng); }
labeled_loop =
    < [A-Za-z_] [-A-Za-z0-9_]* > { n = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, yytext, yyleng); } ':' ws+ &( ( 'for' | 'while' | 'until' | 'loop' | 'repeat' ) ![-A-Za-z0-9_] )
    ( s:while_stmt | s:loop_stmt | s:for_stmt ) { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LABEL, n, s); }
    | &{0} n:loop_name

has_stmt =
    'has' ws+ ( attr_type ws+ )? '(' - a:has_item { a = PVIP_node_new_children1(&(G->data), PVIP_NODE_STATEMENTS, a); } ( - ',' - b:has_item { PVIP_node_push_child(a, b); } )* ( - ',' )? - ')' attr_traits ( - '=' - expr )? eat_terminator { $$ = a; }
    |
    {default=NULL; t=NULL; sh=NULL; p6_has_emb = 0; p6_has_rw = 0; } ( 'has' | 'HAS' { p6_has_emb = 1; } ) ws+ ( t:attr_type ws+ )? v:attr_vars
    ( '[' - sh:integer_int - ']' )? attr_traits ( -  '=' - default:expr
        | - '.=' - mi:ident { ma=NULL; } ( ma:paren_args | ':' ![:] - ma:bare_args )? {
            PVIPNode *ti = t ? PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, t->pv->buf, t->pv->len) : PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "Any", 3);
            default = ma ? PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, ti, mi, ma) : PVIP_node_new_children2(&(G->data), PVIP_NODE_METHODCALL, ti, mi); }
      )? eat_terminator {
        $$ = CHILDREN2(PVIP_NODE_HAS, v, MAYBE(default));
        if (t || p6_has_emb || sh) PVIP_node_push_child($$, MAYBE(t)); /* 3rd child: the type (a CStruct field type) */
        if (p6_has_emb || sh) /* 4th: HAS (embedded struct or array) and the shape of `@.a[4] is CArray`: shape * 2 + HAS */
            PVIP_node_push_child($$, PVIP_node_new_int(&(G->data), PVIP_NODE_INT, (sh ? sh->iv * 2 : 0) + p6_has_emb));
        if (p6_has_rw) $$->line_number |= PVIP_IS_RW;
    }
has_item = v:attr_vars { $$ = CHILDREN2(PVIP_NODE_HAS, v, NOP()); }
# has Int $.x / has Array[Str] $!a / has Foo::Bar:D $.b / has int32 $.n: the type is only used by CStruct classes
attr_type = '::?CLASS' ( ':' [DU_] )? { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "Any", 3); }
    | < [A-Za-z_] [A-Za-z0-9_]* ( '::' [A-Za-z_] [A-Za-z0-9_]* )* ( ':' [DU_] )? ( '[' [^\]]* ']' )? > {
    $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng);
}
# has $.x is rw / is required / is default(5) / is CArray: the traits are accepted and ignored
attr_traits = ( ws+ ( 'is' ws+ 'rw' ![-a-zA-Z0-9_] { p6_has_rw = 1; } | 'is' ws+ [a-zA-Z] [-a-zA-Z]* ( '(' [^)]* ')' | '<' [^>]* '>' )? | 'handles' ws+ ( qw | string | variable | '(' expr ')' | '*' ) | 'does' ws+ ident | 'where' ws+ item_assignment_expr ) )*

# $.var
# $!var
# @!var
# @.var
attr_vars =
    < ( [$@%] [.!]? | '&' [.!] ) [A-Za-z_] ( [A-Za-z0-9_] | [-'] [A-Za-z_] )* > {
        $$=PVIP_node_new_string(&(G->data), PVIP_NODE_ATTRIBUTE_VARIABLE, yytext, yyleng);
    }
    | scalar

multi_method_stmt =
    'proto' ws - method_stmt { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_NOP); }
    | ( 'my' | 'our' ) ws+ m:multi_method_stmt { $$ = m; }
    | 'multi' ws - m:method_stmt { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_MULTI, m); }
    | method_stmt

method_stmt =
    { p=NULL; rt=NULL; } 'method' ws - ( i:opname | i:ident | i:privname ) ( - '(' - p:params? - ( rt:rettype - )? ')' )? ( - returns_type )? sub_traits - b:body { b = p6_retlit(&(G->data), b, rt); $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_METHOD, i, MAYBE(p), p6_invocant(&(G->data), p, b)); }
    | { p=NULL; rt=NULL; } 'submethod' ws - i:ident ( - '(' - p:params? - ( rt:rettype - )? ')' )? sub_traits - b:body { b = p6_retlit(&(G->data), b, rt); $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_SUBMETHOD, i, MAYBE(p), b); }

normal_stmt = return_stmt | loopctl !( - [-+*/~.,<=>&|] ) !( ws+ ( 'and' | 'or' | 'xor' | '??' ) ws ) | expr

# constant LIB = 'foo'; constant $x = 1; (also `is export`): a variable of the scope, LIB is read as an ident
constant_stmt =
    ( ( 'my' | 'our' ) ws+ ( !'constant' ident ws+ )? )? 'constant' ws+ ( ident ws+ &[$@%A-Za-z_] !'is' )? v:constant_var ( - 'is' ws+ is_item )* - ( '=' | ':=' ) - e:expr eat_terminator {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LIST_ASSIGNMENT,
                 PVIP_node_new_children2(&(G->data), PVIP_NODE_MY, NOP(), v), e);
    }
constant_var = '\\'? < [$@%]? [A-Za-z_] ( [A-Za-z0-9_] | '-' [A-Za-z_] )* > {
    $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, yytext, yyleng);
}

sigilless = < [A-Za-z_] ( [A-Za-z0-9_] | '-' [A-Za-z_] )* > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, yytext, yyleng); }

return_stmt = 'return' ws e:expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_RETURN, e); }
    | 'return' ![-a-zA-Z0-9_] - &( ';' | '}' | !. ) { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_RETURN); } # bare return: Nil

# the block form first: eat_terminator also succeeds without a `;` in front of the block
module_stmt = 'module' ws+ pkg:pkg_name - b:block { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_MODULE, pkg, b); }
    | 'module' ws pkg:pkg_name eat_terminator { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_MODULE, pkg); }

# unit module Foo; / unit class Foo; ..: the rest of the file is the body
unit_stmt =
    'unit' ws+ ( 'module' | 'package' ) ws+ pkg:pkg_name ( - 'is' ws+ is_item )* eat_terminator {
        $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_MODULE, pkg);
    }
    | { is=NULL; s=NULL; } 'unit' ws+ 'class' ws+ i:ident - is:is_does_list? eat_terminator - s:statementlist? {
        $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_CLASS, i, MAYBE(is),
                 s ? PVIP_node_new_children1(&(G->data), PVIP_NODE_BLOCK, s) : PVIP_node_new_children(&(G->data), PVIP_NODE_BLOCK));
    }
    | { s=NULL; } 'unit' ws+ 'role' ws+ i:ident eat_terminator - s:statementlist? {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_ROLE, i,
                 s ? PVIP_node_new_children1(&(G->data), PVIP_NODE_BLOCK, s) : PVIP_node_new_children(&(G->data), PVIP_NODE_BLOCK));
    }

# use Perl:ver<6.*>; use Foo <a b>; use Foo :ALL; use lib 'dir';
# USE(name [, PAIR(ver, ..)] [, ARGS(import list)]). The node is made by the last action: a sub-rule
# (pkg_name, expr) leaves its own value in $$.
use_stmt =
    { v=NULL; a=NULL; } 'use ' - pkg:pkg_name v:use_ver? ( ws+ a:expr )? eat_terminator {
        $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_USE, pkg);
        if (v) PVIP_node_push_child($$, v);
        if (a) PVIP_node_push_child($$, PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, a));
    }
    | 'need' ws+ pkg:pkg_name eat_terminator { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_NEED, pkg); }
use_ver = ':ver<' < [^>]+ > '>' {
    $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR,
             PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "ver", 3),
             PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng));
}

pkg_name = < [a-zA-Z_] ( [a-zA-Z0-9_] | '-' [a-zA-Z_] )* ( '::' [a-zA-Z0-9_]+ ( '-' [a-zA-Z_] [a-zA-Z0-9_]* )* )* > {
    $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, yytext, yyleng);
}

while_stmt =
    w:while_until - cond:expr { PVIP_node_push_child(w,cond); } - (
            b:block {
                PVIP_node_push_child(w,b);
                $$ = w;
            }
            | '->' - p:params - b:block { /* while EXPR -> $x { .. } */
                PVIP_node_push_child(w, p6_condblock(&(G->data), &w->children.nodes[0], 0, p, b));
                $$ = w;
            }
        )

loop_stmt =
    'loop' ![-a-zA-Z0-9_] - '(' - i:expr? - ';' - c:expr? - ';' - st:expr? - ')' - b:block {
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_LOOP, i ? i : NOP(), c ? c : NOP(), st ? st : NOP(), b);
    }
    | 'repeat' ![-a-zA-Z0-9_] - b:block - w:repeat_cond - c:expr {
        PVIP_node_push_child(w, c);
        PVIP_node_push_child(w, b);
        PVIP_node_push_child(w, PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 1)); /* the body runs before the first test */
        $$ = w;
    }
    | 'repeat' ![-a-zA-Z0-9_] - w:repeat_cond - c:expr - { p=NULL; } ( '->' - p:params - )? b:block { /* repeat while COND [-> $x] {..} */
        PVIPNode *cond = c;
        if (p) b = p6_condblock(&(G->data), &cond, 0, p, b);
        PVIP_node_push_child(w, cond);
        PVIP_node_push_child(w, b);
        PVIP_node_push_child(w, PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 1));
        $$ = w;
    }
    | 'loop' ![-a-zA-Z0-9_] - b:block {
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_LOOP, NOP(), NOP(), NOP(), b);
    }

repeat_cond =
    'while' ![-a-zA-Z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_WHILE); }
    | 'until' ![-a-zA-Z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_UNTIL); }

while_until =
    'while' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_WHILE); }
    | 'until' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_UNTIL); }

given_stmt =
    'given' ![-a-zA-Z0-9_] - src:expr - body:block { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FOR, PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, src), body);
        $$->line_number |= PVIP_IS_WHEN; }
    | 'given' ![-a-zA-Z0-9_] - src:expr - &'->' body:lambda { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FOR, PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, src), body); } # given E -> $x {..}

when_stmt =
    'when' ![-a-zA-Z0-9_] - e:expr - b:block {
        /* when E { B }  ==  if $_ ~~ E { B; next } */
        PVIPNode *topic = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "$_", 2);
        PVIPNode *m = PVIP_node_new_children2(&(G->data), PVIP_NODE_SMART_MATCH, topic, e);
        PVIPNode *st = PVIP_node_new_children2(&(G->data), PVIP_NODE_STATEMENTS, b, p6_whennext(&(G->data)));
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_IF, m, st);
        $$->line_number |= PVIP_IS_WHEN;
    }
    | 'default' ![-a-zA-Z0-9_] - b:block {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_STATEMENTS, b, p6_whennext(&(G->data)));
        $$->line_number |= PVIP_IS_WHEN;
    }

# CONTROL { when CX::Warn { .. } }: there are no control exceptions, the handler is never run
control_stmt = 'CONTROL' ![-a-zA-Z0-9_] - block { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_NOP); }

catch_stmt =
    'CATCH' ![-a-zA-Z0-9_] - b:block { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_CATCH, b); }

for_stmt =
    'for' - src:expr - body:block { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FOR, src, body); }
    | 'for' - src:expr - body:lambda { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FOR, src, body); }

unless_stmt = 
        { body=NULL; } 'unless' - cond:expr - '{' - body:statementlist? - '}' {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_UNLESS, cond, MAYBE(body));
        }
        # workaround for `unless Mu { }`
        | { body=NULL; } 'unless' - cond:ident - '{' - body:statementlist? - '}' {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_UNLESS, cond, MAYBE(body));
        }

if_stmt = c:cond_kw - e:expr - { p=NULL; b=NULL; } ( '->' - p:params - )? '{' - b:statementlist? - '}' {
            int k = (int)c->iv;
            b = k || p ? p6_condblock(&(G->data), &e, k, p, b) : MAYBE(b);
            if (!k && !p) p6_cond_var = NULL;
            a = PVIP_node_new_children2(&(G->data), PVIP_NODE_IF, e, b);
        }
        (
            ws+ c:elsif_kw - e:expr - { p=NULL; b=NULL; } ( '->' - p:params - )? '{' - b:statementlist? - '}' {
                int k = (int)c->iv;
                b = k || p ? p6_condblock(&(G->data), &e, k, p, b) : MAYBE(b);
                if (!k && !p) p6_cond_var = NULL;
                PVIP_node_push_child(a, PVIP_node_new_children2(&(G->data), PVIP_NODE_ELSIF, e, b));
            }
        )*
        (
            ws+ 'else' ![-A-Za-z0-9_] - { p=NULL; b=NULL; } ( '->' - p:params - )? '{' - b:statementlist? - '}' {
                if (p) b = p6_condblock(&(G->data), NULL, 3, p, b);
                if (b) PVIP_node_push_child(a, PVIP_node_new_children1(&(G->data), PVIP_NODE_ELSE, b));
            }
        )? { $$ = a; }
    | &{0} a:cond_kw
cond_kw = 'if' ![-A-Za-z0-9_] { $$ = PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 0); }
    | 'without' ![-A-Za-z0-9_] { $$ = PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 2); }
    | 'with' ![-A-Za-z0-9_] { $$ = PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 1); }
elsif_kw = 'elsif' ![-A-Za-z0-9_] { $$ = PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 0); }
    | 'orwith' ![-A-Za-z0-9_] { $$ = PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 1); }

paren_args = '(' - a:expr - ','? - ')' {
        /* f((1, 2, 3)): a parenthesized list is one argument, f(1, 2, 3) are three */
        if (a->type == PVIP_NODE_LIST && !(a->line_number & PVIP_PAREN_LIST)) {
            $$ = a;
            PVIP_node_change_type($$, PVIP_NODE_ARGS);
        } else {
            $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, a);
        }
    }
    | '(' - a:semi_lists - ')' { $$ = a; PVIP_node_change_type($$, PVIP_NODE_ARGS); }
    | '(' - ')' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_ARGS); }

# (1, 2; 3, 4): a list of lists
# EXPR if COND for LIST inside $( )
mod_for = { c=NULL; } e:expr - ( 'if' ![-a-zA-Z0-9_] - c:expr - )? 'for' ![-a-zA-Z0-9_] - l:expr {
        PVIPNode *fb = PVIP_node_new_children1(&(G->data), PVIP_NODE_BLOCK, PVIP_node_new_children1(&(G->data), PVIP_NODE_STATEMENTS, c ? PVIP_node_new_children2(&(G->data), PVIP_NODE_IF_EXPR, c, e) : e));
        $$ = p6_do_stmt(&(G->data), PVIP_node_new_children2(&(G->data), PVIP_NODE_FOR, l, fb)); }
semi_lists = a:semi_list { a = PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, a); } ( - ';' - b:semi_list { PVIP_node_push_child(a, b); } )+ { $$ = a; }
semi_list = '(' - ')' &( - ';' ) { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_LIST); }
    | e:list_prefix_expr { $$ = e->type == PVIP_NODE_LIST ? e : PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, e); $$->line_number |= PVIP_PAREN_LIST; }
    | &( ';' | ')' ) { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_LIST); $$->line_number |= PVIP_PAREN_LIST; }

bare_args = a:loose_unary_expr {
        $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, a);
        a=$$;
    } ( ':' ws+ b:loose_unary_expr { PVIP_node_push_child(a, b); $$=a; } )? (
        ( - ',' - b:loose_unary_expr | ws* &( ':' ( '!' [A-Za-z] | [A-Za-z0-9] | [$@%&] [A-Za-z<] ) ) b:pair ) {
            PVIP_node_push_child(a, b);
            $$=a;
        }
    )* ( # say (1, 2) Z+ (3, 4): looser than the comma
        &( - [ZX] ( ![-_a-zA-Z0-9] | metaop_base ) | - 'minmax' ws | - ( '...' | '…' ) ![-._a-zA-Z] )
        { if (a->children.size == 1) p6_lil = a->children.nodes[0]; else { p6_lil = a; PVIP_node_change_type(a, PVIP_NODE_LIST); } }
        r:list_infix_rest { a = PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, r); }
    )? { $$ = a; }

expr = sequencer_expr

# TODO
sequencer_expr = a:loose_or_expr ( - '==>' !'>' - b:loose_or_expr { a = p6_feed(&(G->data), a, b); } | - '<==' - b:loose_or_expr { a = p6_feed(&(G->data), b, a); } )* { $$ = a; }

loose_or_expr =
    f1:loose_and_expr (
        - 'or' ![a-zA-Z0-9_] - f2:loose_and_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_OR, f1, f2); f1=$$; }
        | - 'orelse' ![a-zA-Z0-9_] - f2:loose_and_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_DOR, f1, f2); f1=$$; } # the first defined one
        | - 'xor' ![a-zA-Z0-9_] - f2:loose_and_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_XOR, f1, f2); f1=$$; }
    )* { $$=f1; }

loose_and_expr =
    f1:list_prefix_expr (
        - 'and' ![a-zA-Z0-9_]      - f2:list_prefix_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_AND, f1, f2); f1=$$; }
        | - 'notandthen' ![a-zA-Z0-9_]  - f2:list_prefix_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_ANDTHEN, f1, f2); PVIP_node_push_child($$, PVIP_node_new_children(&(G->data), PVIP_NODE_TRUE)); f1=$$; }
        | - 'andthen' ![a-zA-Z0-9_]  - f2:list_prefix_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_ANDTHEN, f1, f2); f1=$$; }
    )* { $$=f1; }

list_prefix_expr =
    '[' a:reduce_operator ']' !'(' - b:list_infix_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_REDUCE, a, b); }
    | '[=]' ws+ l:list_infix_expr { /* [=] $a, $b, 42: from the right */
        int k;
        if (l->type == PVIP_NODE_LIST && l->children.size > 1) {
            $$ = l->children.nodes[l->children.size - 1];
            for (k = (int)l->children.size - 2; k >= 0; k--) $$ = CHILDREN2(PVIP_NODE_LIST_ASSIGNMENT, l->children.nodes[k], $$);
        } else $$ = l; }
    | l:list_infix_expr { $$=l; } (
        - '[' o:metaop_base ']=' ![=>] - r:list_prefix_expr { /* $x [+]= 6, 7 */
            $$ = CHILDREN2(PVIP_NODE_INPLACE_EXPR, l, PVIP_node_new_children4(&(G->data), PVIP_NODE_METAOP, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "I", 1), o, l, r));
            l = $$;
        }
        |
        # infix:<=>, list assignment
        - '⚛'? '=' !'=' - r:list_prefix_expr {
            l = CHILDREN2(PVIP_NODE_LIST_ASSIGNMENT, l, r);
            $$=l;
        }
        | - 'orelse=' ![=>] - r:list_prefix_expr { l = CHILDREN2(PVIP_NODE_INPLACE_EXPR, l, CHILDREN2(PVIP_NODE_DOR, l, r)); $$=l; }
        | - 'notandthen=' ![=>] - r:list_prefix_expr { l = CHILDREN2(PVIP_NODE_INPLACE_EXPR, l, PVIP_node_new_children4(&(G->data), PVIP_NODE_METAOP, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "I", 1), PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "notandthen", 10), l, r)); $$=l; }
        | - 'andthen=' ![=>] - r:list_prefix_expr { l = CHILDREN2(PVIP_NODE_INPLACE_EXPR, l, CHILDREN2(PVIP_NODE_LOGICAL_ANDTHEN, l, r)); $$=l; }
        | - 'or=' ![=>] - r:list_prefix_expr { l = CHILDREN2(PVIP_NODE_INPLACE_EXPR, l, CHILDREN2(PVIP_NODE_LOGICAL_OR, l, r)); $$=l; }
        | - 'and=' ![=>] - r:list_prefix_expr { l = CHILDREN2(PVIP_NODE_INPLACE_EXPR, l, CHILDREN2(PVIP_NODE_LOGICAL_AND, l, r)); $$=l; }
        # infix:<:=>, run-time binding
        | - ':=' !'=' - r:list_prefix_expr {
            l = CHILDREN2(PVIP_NODE_BIND, l, r);
            $$=l;
        }
        # infix:<::=>, bind and make readonly
        | - '::=' !'=' - r:list_prefix_expr {
            l = CHILDREN2(PVIP_NODE_BINDAND_MAKE_READONLY, l, r);
            $$=l;
        }
    )*

# the base operator of a metaoperator: Xop Zop Rop >>op<< [op] [\op]
metaop_sym = < '!' ( '===' | '=:=' | '==' | '<=' | '>=' | '<' | '>' | '~~' | 'eqv' | 'eq' | 'ne' | 'before' | 'after' ) > ![-=a-zA-Z] { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | < ( '[' '&' [A-Za-z_] ( [A-Za-z0-9_:] | '-' | '<' [^>\]]+ '>' )* ']' | '[' ( [-+*/~%<>=|&^?.] | [A-Za-z] )+ ']' | '!=:=' | '=:=' | '+<' ![<=] | '+>' ![>=] | [ZXR] ( [-+*/~%] | '==' | '<=>' | 'eq' | 'cmp' ) | '**' | '=>' | '<=>' | '===' | '==' | '!=' | '<=' | '>=' | '~~' | '&&' | '||' | '//' | '+&' | '+|' | '+^' | '%%' | '+' | '-' | '*' | '/' | '%' | '~' | '<' | '>' | ',' | '|' | '&' ![A-Za-z_] | '^' !'^' ) > {
        $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
metaop_word = < ( 'before' | 'after' | 'unicmp' | 'coll' | 'cmp' | 'leg' | 'eqv' | 'eq' | 'ne' | 'lt' | 'gt' | 'le' | 'ge' | 'min' | 'max' | 'gcd' | 'lcm' | 'div' | 'mod' | 'andthen' | 'and' | 'orelse' | 'or' | 'xor' ) > ![-a-zA-Z0-9_] {
        $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
metaop_rep = < ( 'xx' | 'x' ) > ![-a-zA-Z0-9_] { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
metaop_base = set_or | set_and | set_pred | metaop_sym | metaop_word | metaop_rep
hyper_l = ( '>>' | '»' ) { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, ">", 1); }
        | ( '<<' | '«' ) { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "<", 1); }

zx_op = < [ZX] > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, 1); }
list_infix_expr = a:comma_operator_expr { p6_lil = a; } r:list_infix_rest { $$ = r; }
# the operators behind the left operand p6_lil
list_infix_rest = &{1} { a = p6_lil; z = NULL; $$ = a; } (
        # @a Z+= @b: @a = @a Z+ @b
        - ( 'Z' | 'X' ) '=' ![=>] - b:comma_operator_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LIST_ASSIGNMENT, a, b); a=$$; }
        | - t:zx_op o:metaop_base '=' !'=' - b:comma_operator_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LIST_ASSIGNMENT, a, PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_zkeep", 8), PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, a, PVIP_node_new_children4(&(G->data), PVIP_NODE_METAOP, t, o, a, b))));
            a=$$;
        }
        |        - 'Z' o:metaop_base - b:comma_operator_expr {
            $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_METAOP, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "Z", 1), o, a, b);
            a=$$;
        }
        | - 'X' o:metaop_base - b:comma_operator_expr {
            $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_METAOP, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "X", 1), o, a, b);
            a=$$;
        }
        | - 'Z' ![-_a-zA-Z0-9] - b:comma_operator_expr {
            if (z == a && a->type == PVIP_NODE_Z) PVIP_node_push_child(a, b);
            else a = PVIP_node_new_children2(&(G->data), PVIP_NODE_Z, a, b);
            z = a; $$ = a;
        }
        | - 'X' ![-_a-zA-Z0-9] - b:comma_operator_expr {
            if (z == a && a->type == PVIP_NODE_X) PVIP_node_push_child(a, b);
            else a = PVIP_node_new_children2(&(G->data), PVIP_NODE_X, a, b);
            z = a; $$ = a;
        }
        | &{0} z:ident
        | - 'minmax' ![-_a-zA-Z0-9] - b:comma_operator_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_MINMAX, a, b);
            a=$$;
        }
        # the sequence operator
        | - ( 'R...' | 'R…' ) ![.^] - b:comma_operator_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_SEQUENCE, b, a); a=$$; }
        | - ( '...^' | '…^' ) - b:comma_operator_expr {
            $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_SEQUENCE, a, b, PVIP_node_new_children(&(G->data), PVIP_NODE_TRUE));
            a=$$;
        }
        | - ( '...' | '…' ) ![-._a-zA-Z] - b:comma_operator_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_SEQUENCE, a, b);
            a=$$;
        }
    )* { $$ = a; }
    | &{0} a:comma_operator_expr

reduce_operator =
    '\\' o:metaop_sym { /* [\+]: the triangle reduce, the list of the partial results */
        char rb[16]; int rn = snprintf(rb, sizeof rb, "\\%.*s", (int)o->pv->len, o->pv->buf);
        $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, rb, rn); }
    | '\\' o:metaop_word {
        char rb[16]; int rn = snprintf(rb, sizeof rb, "\\%.*s", (int)o->pv->len, o->pv->buf);
        $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, rb, rn); }
    | '\\' < ( '^^' | '//' | '||' | '&&' | 'xor' | 'xx' | 'x' | '=>' | ',' | '...' | 'minmax' | 'mod' | 'div' | 'eqv' | '===' | [ZX] ) > &']' { char rb[16]; int rn = snprintf(rb, sizeof rb, "\\%.*s", yyleng, yytext);
        $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, rb, rn); }
    | ( set_or | set_and | set_pred ) &']'
    | metaop_sym &']'
    | '\\' o:uinfix &']' { $$ = p6_uopname(&(G->data), o, 1); }
    | o:uinfix &']' { $$ = p6_uopname(&(G->data), o, 0); }
    | < ( '>>' | '<<' | '»' | '«' ) ( [-+*/~%] | '**' | 'xx' | 'x' ) ( '>>' | '<<' | '»' | '«' ) > &']' { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | < ( '~' [&|^] | [XZ] '['  ( ![\]] . )+ ']' | [XZR] ( '<=>' | '<=' | '>=' | '==' | '!=' | '=>' | '<' | '>' | '**' | '*' | '+' | '-' | '/' | '%%' | '%' | '~~' | '~' | ',' | '||' | '&&' | '//' | [a-z]+ )? ) > &']' { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | < '**' > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | < '*' > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | < '+' ![<>=] > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | < '-' > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | < '/' > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | < '%' ![%] > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | < '~' ![~] > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | < ( '<=' | '>=' | '==' | '!=' | '&&' | '||' ) > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | < ( '<' | '>' ) ![=] > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | < ( 'min' | 'max' | 'gcd' | 'lcm' | 'eq' | 'ne' | 'lt' | 'gt' | 'le' | 'ge' | 'and' | 'or' ) ![-a-zA-Z0-9_] > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | 'R' '-' { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "R-", 2); }
    | < ( 'minmax' | 'xx' | 'x' | 'xor' | '^^' | 'mod' | 'div' | 'eqv' | '===' | '=:=' | '!=' | '~|' | '~&' | '~^' | '?|' | '?&' | '?^' | '|' | '&' | '^' | '...' | '=>' ) > &']' { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | metaop_sym &']'
    | metaop_word &']'

# a list in parens is one item: (1, 2), 3 has two elements (PVIP_PAREN_LIST marks the parenthesized list)
comma_operator_expr = a:loose_unary_expr { $$=a; } ( ( - ',' - b:loose_unary_expr | ws* &( ':' ( '!' [A-Za-z] | [A-Za-z0-9] | [$@%&] [A-Za-z<] ) ) b:pair ) {
        if (a->type==PVIP_NODE_LIST && !(a->line_number & PVIP_PAREN_LIST)) {
            PVIP_node_push_child(a, b);
            $$=a;
        } else {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LIST, a, b);
            a=$$;
        }
    } )* ( - ',' {
        if (a->type==PVIP_NODE_LIST && !(a->line_number & PVIP_PAREN_LIST)) {
            $$=a;
        } else {
            $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, a);
            a=$$;
        }
    } )?

# L
loose_unary_expr =
    'not' ![-a-zA-Z0-9] - f1:loose_unary_expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_NOT, f1); }
    | 'so' ![-a-zA-Z0-9] - f1:loose_unary_expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_SO, f1); }
    | f1:item_assignment_expr { $$=f1 }

# `word => value` quotes the word, also a term name: e => 1, pi => 2, if => 3
pair_key = < [A-Za-z_] ( [A-Za-z0-9_] | [-'] [A-Za-z_] )* > &(- '=>') { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, yytext, yyleng); }
item_assignment_expr =
    k:pair_key - '=>' - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, k, b); }
    | a:conditional_expr (
        - (
              '=>'  - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR,             a, b); a=$$; }
            | '⚛+=' - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_ADD, a, b); a=$$; }
            | ( '⚛-=' | '⚛−=' ) - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_SUB, a, b); a=$$; }
            | '+='  - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_ADD,      a, b); a=$$; }
            | '-='  - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_SUB,      a, b); a=$$; }
            | '*='  - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_MUL,      a, b); a=$$; }
            | '/='  - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_DIV,      a, b); a=$$; }
            | '%='  - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_MOD,      a, b); a=$$; }
            | '**=' - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_POW,      a, b); a=$$; }
            | '//=' - ( &( ( 'so' | 'not' ) ws ) b:loose_unary_expr | b:item_assignment_expr ) { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_EXPR, a, PVIP_node_new_children2(&(G->data), PVIP_NODE_DOR, a, b)); a=$$; }
            | '||=' - ( &( ( 'so' | 'not' ) ws ) b:loose_unary_expr | b:item_assignment_expr ) { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_EXPR, a, PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_OR, a, b)); a=$$; }
            | '&&=' - ( &( ( 'so' | 'not' ) ws ) b:loose_unary_expr | b:item_assignment_expr ) { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_EXPR, a, PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_AND, a, b)); a=$$; }
            | '+|=' - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_BIN_OR,   a, b); a=$$; }
            | '+&=' - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_BIN_AND,  a, b); a=$$; }
            | '+^=' - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_BIN_XOR,  a, b); a=$$; }
            | '+<=' - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_BLSHIFT,  a, b); a=$$; }
            | '+>=' - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_BRSHIFT,  a, b); a=$$; }
            | op:set_asg '=' - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_EXPR, a, p6_setnode(&(G->data), op, a, b)); a=$$; }
            | < ( '~&' | '~|' | '~^' | '?&' | '?|' | '?^' | '~<' | '~>' | '^^' | 'xx' | 'xor' | 'gcd' | 'lcm' | 'div' | 'mod' | 'min' | 'max' ) > '=' ![=>~] { op = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); } - b:item_assignment_expr {
                $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_EXPR, a, PVIP_node_new_children4(&(G->data), PVIP_NODE_METAOP, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "I", 1), op, a, b)); a=$$; }
            | op:uinfix '=' - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_EXPR, a, PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, op, PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, a, b))); a=$$; }
            | '~='  - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_CONCAT_S, a, b); a=$$; }
            | 'x='  - b:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_REPEAT_S, a, b); a=$$; }
            | '.='  - b:ident ':' ![:] - c:bare_args { $$ = p6_dotassign(&(G->data), a, PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, b, c)); a=$$; }
            | '.='  - b:item_assignment_expr { $$ = p6_dotassign(&(G->data), a, b); if (!$$) $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_NOP, a, b); a=$$; }
        )
    )* { $$=a; }

conditional_expr = e1:flipflop ( - '??' - e2:cond_arm - '!!' - e3:cond_arm { e1 = PVIP_node_new_children3(&(G->data), PVIP_NODE_CONDITIONAL, e1, e2, e3); } )? { $$ = e1; }
cond_arm = item_assignment_expr

# A ff B: true from A up to B (fff: B is not tested in the step where A became true; ^ff, ff^: without the ends)
flipflop = a:tight_or ( - < '^'? 'ff' 'f'? '^'? > ![-a-zA-Z0-9_=(] { o = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); } - b:tight_or {
        static int ffn;
        a = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_ff", 5),
              PVIP_node_new_children5(&(G->data), PVIP_NODE_ARGS, PVIP_node_new_int(&(G->data), PVIP_NODE_INT, ++ffn), o, p6_thunk(&(G->data), a), p6_thunk(&(G->data), b), p6_topicvar(&(G->data)))); }
    )? { $$ = a; }
    | &{0} o:tight_or

tight_or = f1:tight_and (
        - '!^^' - f2:tight_and { f1 = PVIP_node_new_children1(&(G->data), PVIP_NODE_NOT, PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_XOR, f1, f2)); }
        | - '!||' - f2:tight_and { f1 = PVIP_node_new_children1(&(G->data), PVIP_NODE_NOT, PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_OR, f1, f2)); }
        | - '||' !'=' - f2:tight_and { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_OR, f1, f2); f1 = $$; }
        | - '^^' - f2:tight_and { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_XOR, f1, f2); f1 = $$; }
        | - o:minmax_op - f2:tight_and { f1 = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, o, PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, f1, f2)); }
        | - '//' !'=' - f2:tight_and { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_DOR, f1, f2); f1 = $$; }
    )* { $$ = f1; }

minmax_op = 'min' ![-=a-zA-Z0-9_(] { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_imin", 7); }
    | 'max' ![-=a-zA-Z0-9_(] { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_imax", 7); }

tight_and = f1:chaining_infix_expr (
        - '!&&' - f2:chaining_infix_expr { f1 = PVIP_node_new_children1(&(G->data), PVIP_NODE_NOT, PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_AND, f1, f2)); }
        | - '&&' !'=' - f2:chaining_infix_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_AND, f1, f2); f1 = $$; }
    )* { $$ = f1; }

#  C  Chaining infix    != == < <= > >= eq ne lt le gt ge ~~ === eqv !eqv (<) (elem)
chaining_infix_expr = f1:structural_infix_expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_CHAIN, f1); f1=$$; } (
          - '==='  - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_VALUE_IDENTITY,          f2); PVIP_node_push_child(f1, tmp); }
        # negated comparisons: their complements (a !< b is a >= b)
        # before / after: cmp gives Less / More
        | - o:set_pred - f2:structural_infix_expr { f1 = PVIP_node_new_children1(&(G->data), PVIP_NODE_CHAIN, p6_setnode(&(G->data), o, f1, f2)); }
        | - 'before' ![-a-zA-Z0-9_] - f2:structural_infix_expr { f1 = p6_cmpis(&(G->data), f1, f2, -1, 0); }
        | - 'after' ![-a-zA-Z0-9_] - f2:structural_infix_expr { f1 = p6_cmpis(&(G->data), f1, f2, 1, 0); }
        | - '!before' ![-a-zA-Z0-9_] - f2:structural_infix_expr { f1 = p6_cmpis(&(G->data), f1, f2, -1, 1); }
        | - '!after' ![-a-zA-Z0-9_] - f2:structural_infix_expr { f1 = p6_cmpis(&(G->data), f1, f2, 1, 1); }
        | - '!eqv' ![a-zA-Z0-9_] - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_EQV, f2); PVIP_node_push_child(f1, tmp);
              f1 = PVIP_node_new_children1(&(G->data), PVIP_NODE_CHAIN, PVIP_node_new_children1(&(G->data), PVIP_NODE_NOT, f1)); }
        | - '!===' - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_VALUE_IDENTITY, f2); PVIP_node_push_child(f1, tmp);
              f1 = PVIP_node_new_children1(&(G->data), PVIP_NODE_CHAIN, PVIP_node_new_children1(&(G->data), PVIP_NODE_NOT, f1)); }
        | - '!=:=' - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_CONTAINER_IDENTITY, f2); PVIP_node_push_child(f1, tmp);
              f1 = PVIP_node_new_children1(&(G->data), PVIP_NODE_CHAIN, PVIP_node_new_children1(&(G->data), PVIP_NODE_NOT, f1)); }
        | - '!==' - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_NE, f2); PVIP_node_push_child(f1, tmp); }
        | - '!<=' - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_GT, f2); PVIP_node_push_child(f1, tmp); }
        | - '!>=' - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_LT, f2); PVIP_node_push_child(f1, tmp); }
        | - '!<' !'<' - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_GE, f2); PVIP_node_push_child(f1, tmp); }
        | - '!>' - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_LE, f2); PVIP_node_push_child(f1, tmp); }
        | - '!eq' ![a-zA-Z0-9_] - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_STRNE, f2); PVIP_node_push_child(f1, tmp); }
        | - '!ne' ![a-zA-Z0-9_] - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_STREQ, f2); PVIP_node_push_child(f1, tmp); }
        | - ( '≅' | '=~=' ) - f2:structural_infix_expr { if (f1->type == PVIP_NODE_CHAIN && f1->children.size == 1) f1 = f1->children.nodes[0];
              f1 = PVIP_node_new_children1(&(G->data), PVIP_NODE_CHAIN, PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6x_approx", 10), PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, f1, f2))); }
        | - '==' !'=' - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_EQ,          f2); PVIP_node_push_child(f1, tmp); }
        | - ( '!=' | '≠' )  - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_NE,          f2); PVIP_node_push_child(f1, tmp); }
        | - '<' !'->' - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_LT,          f2); PVIP_node_push_child(f1, tmp); }
        | - ( '<=' | '≤' )  - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_LE,          f2); PVIP_node_push_child(f1, tmp); }
        | - '>'   - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_GT,          f2); PVIP_node_push_child(f1, tmp); }
        | - ( '>=' | '≥' )  - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_GE,          f2); PVIP_node_push_child(f1, tmp); }
        | - '~~'  - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_SMART_MATCH, f2); PVIP_node_push_child(f1, tmp); }
        | - '!~~' - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_NOT_SMART_MATCH, f2); PVIP_node_push_child(f1, tmp); }
        | - 'eqv' - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_EQV,         f2); PVIP_node_push_child(f1, tmp); }
        | - 'eq'  - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_STREQ,       f2); PVIP_node_push_child(f1, tmp); }
        | - 'ne'  - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_STRNE,       f2); PVIP_node_push_child(f1, tmp); }
        | - 'gt'  - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_STRGT,       f2); PVIP_node_push_child(f1, tmp); }
        | - 'ge'  - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_STRGE,       f2); PVIP_node_push_child(f1, tmp); }
        | - 'lt'  - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_STRLT,       f2); PVIP_node_push_child(f1, tmp); }
        | - 'le'  - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_STRLE,       f2); PVIP_node_push_child(f1, tmp); }
        | - '=:='  - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_CONTAINER_IDENTITY,       f2); PVIP_node_push_child(f1, tmp); }
        # !=== and !=:=: the negated identities
        | - '!===' - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_VALUE_IDENTITY, f2); PVIP_node_push_child(f1, tmp);
              f1 = PVIP_node_new_children1(&(G->data), PVIP_NODE_CHAIN, PVIP_node_new_children1(&(G->data), PVIP_NODE_NOT, f1)); }
        | - '!=:=' - f2:structural_infix_expr { PVIPNode* tmp = PVIP_node_new_children1(&(G->data), PVIP_NODE_CONTAINER_IDENTITY, f2); PVIP_node_push_child(f1, tmp);
              f1 = PVIP_node_new_children1(&(G->data), PVIP_NODE_CHAIN, PVIP_node_new_children1(&(G->data), PVIP_NODE_NOT, f1)); }
    )* { if (f1->children.size==1) { $$=f1->children.nodes[0]; } else { $$=f1; } }

structural_infix_expr =
    a1:named_unary_expr (
        - '^..^' - a2:named_unary_expr { $$=PVIP_node_new_children3(&(G->data), PVIP_NODE_RANGE, a1, a2, PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 3)); a1=$$; }
        | - '^..' !'.' - a2:named_unary_expr { $$=PVIP_node_new_children3(&(G->data), PVIP_NODE_RANGE, a1, a2, PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 1)); a1=$$; }
        | - '..^' - a2:named_unary_expr { $$=PVIP_node_new_children3(&(G->data), PVIP_NODE_RANGE, a1, a2, PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 2)); a1=$$; }
        | - '..' !'.' - a2:named_unary_expr { $$=PVIP_node_new_children2(&(G->data), PVIP_NODE_RANGE, a1, a2); a1=$$; }
        | - 'cmp' ![a-z] - a2:named_unary_expr { $$=PVIP_node_new_children2(&(G->data), PVIP_NODE_CMP, a1, a2); a1=$$; }
        | - ( 'unicmp' | 'coll' ) ![-a-zA-Z0-9_] - a2:named_unary_expr { /* by the Unicode Collation Algorithm */
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_unicmp", 9), PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, a1, a2)); a1=$$; }
        | - 'leg' ![a-z] - a2:named_unary_expr { $$=PVIP_node_new_children2(&(G->data), PVIP_NODE_LEG, a1, a2); a1=$$; }
        | - '<=>' - a2:named_unary_expr { $$=PVIP_node_new_children2(&(G->data), PVIP_NODE_NUM_CMP, a1, a2); a1=$$; }
        # $x but Role, $x but role { .. }, $x but True: a copy of the object with the role (or a value method) mixed in
        | - 'but' ![-a-zA-Z0-9_] - a2:named_unary_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_but", 6),
                                         PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, a1, a2));
            a1=$$; }
        # $x does Role: the same, stored into $x
        | - 'does' ![-a-zA-Z0-9_] - a2:named_unary_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INPLACE_EXPR, a1,
                   PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_but", 6),
                                           PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, a1, a2)));
            a1=$$; }
    )* { $$=a1; }

# user operators defined with sub infix:<op> / prefix:<op> / postfix:<op>, found by a text scan of the source
uinfix = &{ p6_uop_mark(G) } < ( &. &{ p6_uop_step(G, 2) } . )+ > &{ p6_uop_done(G, 2) } { char nb[96]; int nn = snprintf(nb, sizeof nb, "infix:<%.*s>", yyleng, yytext); $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, nb, nn); }
uprefix = &{ p6_uop_mark(G) } < ( &. &{ p6_uop_step(G, 0) } . )+ > &{ p6_uop_done(G, 0) } { char nb[96]; int nn = snprintf(nb, sizeof nb, "prefix:<%.*s>", yyleng, yytext); $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, nb, nn); }
upostfix = &{ p6_uop_mark(G) } < ( &. &{ p6_uop_step(G, 1) } . )+ > &{ p6_uop_done(G, 1) } { char nb[96]; int nn = snprintf(nb, sizeof nb, "postfix:<%.*s>", yyleng, yytext); $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, nb, nn); }

# a sigilless parameter name
slname = < varname > &{ p6_sl_name(yytext) }
# a constant or an enum key takes no arguments: `Mon + 1` is no call Mon(+1)
termname = < varname ( '::' varname )* > &{ p6_term_name(yytext) }

funcall =
    !slname !uprefix !reserved i:ident '(' - a:term ':' &( ws | ')' ) - { b=NULL; } ( b:bare_args - )? ')' {
        $$ = b ? PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, a, i, b) : PVIP_node_new_children2(&(G->data), PVIP_NODE_METHODCALL, a, i); }
    | !slname !uprefix !reserved !( 'gather' ws+ !'{' ) i:ident - a:paren_args {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, i, a);
    }
    | funcall_inv
    | funcall_blk
    # `Foo !! 3`: the else of ?? !!, no call of Foo
    | !slname !termname !uprefix !reserved !( 'gather' ws+ !'{' ) !( 'q' 'q'? ws+ ':' ) !( [A-Z] [-A-Za-z0-9_:]* ws+ ( '->' | '<' ws ) ) i:ident ws+ !'{' !( '!!' ws ) a:bare_args {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, i, a);
    }

funcall_blk = !slname !termname !uprefix !reserved i:ident ws+ b:block - ':' ws+ a:bare_args { /* f { .. } : 1, 2 */
        $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, PVIP_node_new_children1(&(G->data), PVIP_NODE_LAMBDA, b), i, a); }
funcall_inv = !slname !( 'q' 'q'? ws+ ':' ) !termname !uprefix !reserved i:ident ws+ &[$@%&A-Z] a:method_postfix_expr ':' &( ws | [;,)] ) { b=NULL; } ( ws+ ![{] b:bare_args )? {
        $$ = b ? PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, a, i, b) : PVIP_node_new_children2(&(G->data), PVIP_NODE_METHODCALL, a, i); }

#  L  Named unary       temp let
named_unary_expr =
    'temp' ws+ v:dyn_var ![<{[] { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_MY, NOP(), v); $$->line_number |= PVIP_IS_WHEN; }   # temp $*CWD = ..: put back at the end of the block
    | ( 'my' | 'our' ) ws+ c:class !'.' { $$ = c; }   # my class / my role: a package (not lexically scoped here)
    | &( ( 'my' | 'our' ) ws+ 'class' ws ) a:method_postfix_expr { $$ = a; }   # my class / our class X {}.new
    # my $ = EXPR: an anonymous variable, its value
    | 'my' ws+ ( ident ws* )? ( ws+ 'is' ws+ trait_name ( '(' - expr? - ')' )? )* < [$@%&] > ( '{' [^}]* '}' )? ![A-Za-z0-9_] &( - [,;)}] | ws+ 'is' ws ) ( ws+ 'is' ws+ trait_name ( '(' - expr? - ')' )? )* { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_MY, NOP(), p6_anon_param(&(G->data), yytext[0] == '&' ? '$' : yytext[0])); }
    | 'my' ws+ ( ident ws* )? [$@%&] ( '[' [^\]]* ']' | '{' ident '}' )? ![-A-Za-z0-9_^.!*?:<({[] - ':'? '=' !'=' - e:item_assignment_expr { $$ = e; }
    # my %h{Any}, my @a[3], my @a[2;2], my $x is default(..), my $x where ..: shape, key type and traits are not kept
    | ( 'my' | 'our' ) ws+ { type=NULL; } ( type:ident ws+ )? v:decl_var ( '[' - [0-9*$] [^\]]* ']' | '{' - ident - '}' | &( ws+ ( 'is' | 'where' | 'of' ) ws ) )
        ( ws+ ( 'is' ws+ trait_name ( '(' - expr? - ')' )? | 'of' ws+ ptype | 'where' ws+ ( block | conditional_expr ) ) )* {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_MY, MAYBE(type), v); }
    | ('my' | 'our') ws+ r:role { $$ = r; }
    # state $x / state Int $x: one variable for all calls of the block, initialised once
    | 'state' ws+ ( ident ws+ )? '$' ![-A-Za-z0-9_^.!*?:<({[] { v = NULL; } ( - '=' !'=' - e:item_assignment_expr { v = e; } )? {
        PVIPNode *an = p6_anon_param(&(G->data), '$');
        $$ = v ? PVIP_node_new_children2(&(G->data), PVIP_NODE_LIST_ASSIGNMENT, PVIP_node_new_children1(&(G->data), PVIP_NODE_STATE, an), v) : PVIP_node_new_children1(&(G->data), PVIP_NODE_STATE, an); }
    | 'state' ws+ '(' - e:expr - ')' { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_MY, NOP(), e); }
    | 'state' ws+ ( !variable ident ws+ )? v:variable { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_STATE, v); v=$$; }
        ( '++' { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_POSTINC, v); }
        | '--' { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_POSTDEC, v); } )?
    | ( 'my' | 'our' | 'state' ) ws+ ( ident ws+ )? '\\' v:sigilless { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_MY, NOP(), v); } # my \x = 5: read as x
    | {type=NULL; } 'my' ws+ type:ptype? - a:junctive_or_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_MY, MAYBE(type), a); }
    | 'our' ws+ ident ws+ &( 'sub' ws ) a:funcdef { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_OUR, a); }
    | 'our' ws+ ident ws+ &( [$@%&] [A-Za-z_(] | '(' ) a:junctive_or_expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_OUR, a); }
    | 'our' ws+ a:junctive_or_expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_OUR, a); }
    # a type name takes no block: if $x ~~ Int { .. }
    | &( ident ws+ [$@%&A-Z] ) funcall_inv
    | &( ident ws+ '{' ) funcall_blk
    | !slname !termname !uprefix !reserved !( 'gather' ws+ !'{' ) !( 'q' 'q'? ws+ ':' ) !( [A-Z] [-A-Za-z0-9_:]* ws+ ( '{' | '->' | '<' ws ) ) i:ident ws+ !( '!!' ws ) a:bare_args { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, i, a); }
    | junctive_or_expr

set_asg = < ( '(|)' | '(^)' | '(+)' | '(-)' | '∪' | '⊖' | '⊎' | '∖' | '(&)' | '(.)' | '∩' | '⊍' ) > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
set_or = < ( '(|)' | '(^)' | '(+)' | '(-)' | '∪' | '⊖' | '⊎' | '∖' ) > !'=' { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
set_and = < ( '(&)' | '(.)' | '∩' | '⊍' ) > !'=' { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
set_pred = < '!'? ( '(elem)' | '(cont)' | '(<=)' | '(>=)' | '(<)' | '(>)' | '(==)' | '∈' | '∉' | '∋' | '∌' | '⊆' | '⊈' | '⊇' | '⊉' | '⊂' | '⊄' | '⊃' | '⊅' | '≡' | '≢' ) > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
junctive_or_expr =
    a:junctive_and_expr (
        - (
            '|' ![|] - b:junctive_and_expr { a = PVIP_node_new_children2(&(G->data), PVIP_NODE_JUNCTIVE_OR, a, b); }
            | o:set_or - b:junctive_and_expr { a = p6_setnode(&(G->data), o, a, b); }
            | '^' ![.^=] !( 'ff' ) - b:junctive_and_expr { a = PVIP_node_new_children2(&(G->data), PVIP_NODE_JUNCTIVE_XOR, a, b); } # one(a, b); not ^.. ^^ ^=
        )
    )* { $$ = a; }

junctive_and_expr =
    a:concatenation_expr (
        - (
            '&' ![&] - b:concatenation_expr { a = PVIP_node_new_children2(&(G->data), PVIP_NODE_JUNCTIVE_AND, a, b); }
            | o:set_and - b:concatenation_expr { a = p6_setnode(&(G->data), o, a, b); }
            | 'S&' ![&] - b:concatenation_expr { a = PVIP_node_new_children2(&(G->data), PVIP_NODE_JUNCTIVE_SAND, a, b); }
        )
    )* { $$ = a; }

#  X  Concatenation     ~  (looser than x: "$" ~ 1 x 3 is "$111")
concatenation_expr =
    l:replication_expr (
        - '~' ![~|&^=] - r:replication_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_STRING_CONCAT, l, r);
            l = $$;
        }
    )* { $$ = l; }

#  L  Replication       x xx
replication_expr =
    l:additive_expr (
        - (
            'xx' ![a-zA-Z0-9_] - r:additive_expr { /* LIST xx N: the list of N copies (p6_xx); of a call N calls */
                $$ = p6_xxnode(&(G->data), l, r);
                l=$$;
            }
            | 'x'  ![a-zA-Z0-9_] - r:additive_expr {
                $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_REPEAT_S, l, r);
                l=$$;
            }
        )
    )* { $$=l; }

additive_expr =
    l:multiplicative_expr (
          - op:uinfix !( '=' ![=] ) - r:multiplicative_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, op, PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, l, r));
            l = $$;
        }
        |           - '+|' - r:symbolic_unary {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_BIN_OR, l, r);
            l = $$;
        }
        # ?| ?& ?^: the boolean operators
        | - '?|' - r:multiplicative_expr { l = PVIP_node_new_children1(&(G->data), PVIP_NODE_SO, PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_OR, l, r)); }
        | - '?&' - r:multiplicative_expr { l = PVIP_node_new_children1(&(G->data), PVIP_NODE_SO, PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_AND, l, r)); }
        | - '?^' - r:multiplicative_expr { l = PVIP_node_new_children1(&(G->data), PVIP_NODE_SO, PVIP_node_new_children2(&(G->data), PVIP_NODE_LOGICAL_XOR, l, r)); }
        # $a [&f] $b: the sub f as an infix
        | ws+ '[' o:metaop_base ']' ![=] - r:multiplicative_expr { l = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL,
              PVIP_node_new_children1(&(G->data), PVIP_NODE_INFIXREF, o), PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, l, r)); }
        | - '[' op:funcref ']' - r:multiplicative_expr { l = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, op, PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, l, r)); }
        | - '+^' - r:symbolic_unary {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_BIN_XOR, l, r);
            l = $$;
        }
        | - '+' ![|<>=] - r1:multiplicative_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_ADD, l, r1);
            l = $$;
          }
        # hyper operators @a >>+<< @b, @a »*» 2 and the reversed Rop (at the precedence of + for every base operator)
        | - hl:hyper_l o:metaop_base '=' hr:hyper_l - r1:multiplicative_expr {
            char kb[4];
            kb[0] = 'h'; kb[1] = hl->pv->buf[0]; kb[2] = hr->pv->buf[0]; kb[3] = 0;
            l = PVIP_node_new_children2(&(G->data), PVIP_NODE_LIST_ASSIGNMENT, l, PVIP_node_new_children4(&(G->data), PVIP_NODE_METAOP, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, kb, 3), o, l, r1)); }
        | - hl:hyper_l o:metaop_base hr:hyper_l - r1:multiplicative_expr {
            char kb[4];
            kb[0] = 'h'; kb[1] = hl->pv->buf[0]; kb[2] = hr->pv->buf[0]; kb[3] = 0;
            $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_METAOP, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, kb, 3), o, l, r1);
            l = $$;
          }
        | - 'R' o:uinfix - r1:multiplicative_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, o, PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, r1, l)); l = $$; }
        | - 'R' o:metaop_base - r1:multiplicative_expr {
            $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_METAOP, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "R", 1), o, l, r1);
            l = $$;
          }
        | - ( '-' ![->] | '−' ) - r2:multiplicative_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_SUB, l, r2);
            l = $$;
          }
        | - '~|' ![<>=] - r1:multiplicative_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_BITWISE_OR, l, r1);
            l = $$;
          }
        | - '~&' ![<>=] - r1:multiplicative_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_BITWISE_AND, l, r1);
            l = $$;
          }
        | - '~^' ![<>=] - r1:multiplicative_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_BITWISE_XOR, l, r1);
            l = $$;
          }
        | - '%%' ![<>=] - r1:multiplicative_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_IS_DIVISIBLE_BY, l, r1);
            l = $$;
          }
        # You may use !%% to mean "not divisible by", though % itself generally has the same effect.
        | - '!%%' ![<>=] - r1:multiplicative_expr {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_NOT_DIVISIBLE_BY, l, r1);
            l = $$;
          }
    )* {
        $$ = l;
    }

mulop_sym = < ( '**' | '*' | '/' !'/' | '%%' | '%' | '+&' | '~&' | '?&' | '+<' !'=' | '+>' !'=' | 'div' | 'mod' | 'gcd' | 'lcm' ) > &( '>>' | '<<' | '»' | '«' ) { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }

multiplicative_expr =
    l:dotty_expr (
        ws+ '.' ws+ r:ident ![-A-Za-z0-9_(] { l = PVIP_node_new_children2(&(G->data), PVIP_NODE_METHODCALL, l, r); $$ = l; }
        # @a »*« @b binds as * does
        | - hl:hyper_l o:mulop_sym hr:hyper_l - r:infix_dot {
            char kb[4];
            kb[0] = 'h'; kb[1] = hl->pv->buf[0]; kb[2] = hr->pv->buf[0]; kb[3] = 0;
            l = PVIP_node_new_children4(&(G->data), PVIP_NODE_METAOP, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, kb, 3), o, l, r); $$ = l; }
        | - ( '*' | '×' ) - r:infix_dot {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_MUL, l, r);
            l = $$;
        }
        | - ( '/' !'/' | '÷' ) - r:infix_dot {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_DIV, l, r);
            l = $$;
        }
        | - '%' !'%' - r:symbolic_unary {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_MOD, l, r);
            l = $$;
        }
        | - '+&' - r:symbolic_unary {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_BIN_AND, l, r);
            l = $$;
        }
        | - '+>' - r:symbolic_unary {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_BRSHIFT, l, r);
            l = $$;
        }
        | - '+<' - r:symbolic_unary {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_BLSHIFT, l, r);
            l = $$;
        }
        | - 'mod' ![-=a-zA-Z0-9_] - r:symbolic_unary {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_MOD, l, r);
            l = $$;
        }
        # f o g, f ∘ g: the function composition
        | - ( 'o' ![-=a-zA-Z0-9_(] | '∘' ) - r:symbolic_unary {
            l = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, p6_composer(&(G->data)), PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, l, r));
        }
        | - 'gcd' ![=a-zA-Z0-9] - r:symbolic_unary {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_GCD, l, r);
            l = $$;
        }
        | - 'lcm' ![=a-zA-Z0-9] - r:symbolic_unary {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LCM, l, r);
            l = $$;
        }
        | - 'div' ![=a-zA-Z0-9] - r:symbolic_unary {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_INTEGER_DIVISION, l, r);
            l = $$;
        }
    )* {
        $$ = l;
    }

# $x .method, 1..3 .map: { .. }: the method call as an infix, looser than the prefix operators
dotty_expr = f1:symbolic_unary (
        ws+ '.' ![.0-9] ' '? f2:ident { f3 = NULL; } ( ':' ![:] ws+ f3:bare_args | f3:paren_args )? {
            f1 = f3 ? PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, f1, f2, f3) : PVIP_node_new_children2(&(G->data), PVIP_NODE_METHODCALL, f1, f2); }
    )* { $$ = f1; }

#  L  Symbolic unary    ! + - ~ ? | || +^ ~^ ?^ ^
# -1 . abs: looser than the prefix operators
infix_dot = f1:symbolic_unary ( ws+ '.' ws+ f2:ident ![-A-Za-z0-9_(] { f1 = PVIP_node_new_children2(&(G->data), PVIP_NODE_METHODCALL, f1, f2); } )* { $$ = f1; }
symbolic_unary =
    op:uprefix - f1:symbolic_unary { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, op, PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, f1)); }
    # +my @a := LIST / +my @a = LIST: the count of the declared array (plan +my @tests = ..)
    |     '+' &( 'my' ws+ [@%] ) f1:list_prefix_expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_UNARY_PLUS, f1); }
    # -« @a, +<< @a, ~« @a, !« @a, ?« @a: the prefix of every element
    | '++' ( '<<' | '«' ) - f1:exponentiation_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LIST_ASSIGNMENT, f1, p6_hypermap(&(G->data), f1, PVIP_node_new_children2(&(G->data), PVIP_NODE_ADD, p6_topicvar(&(G->data)), PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 1)))); }
    | '--' ( '<<' | '«' ) - f1:exponentiation_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LIST_ASSIGNMENT, f1, p6_hypermap(&(G->data), f1, PVIP_node_new_children2(&(G->data), PVIP_NODE_SUB, p6_topicvar(&(G->data)), PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 1)))); }
    | '-' ( '<<' | '«' ) - f1:exponentiation_expr { $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children1(&(G->data), PVIP_NODE_UNARY_MINUS, p6_topicvar(&(G->data)))); }
    | '+' ( '<<' | '«' ) - f1:exponentiation_expr { $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children1(&(G->data), PVIP_NODE_UNARY_PLUS, p6_topicvar(&(G->data)))); }
    | '~' ( '<<' | '«' ) - f1:exponentiation_expr { $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children1(&(G->data), PVIP_NODE_STRINGIFY, p6_topicvar(&(G->data)))); }
    | '!' ( '<<' | '«' ) - f1:exponentiation_expr { $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children1(&(G->data), PVIP_NODE_NOT, p6_topicvar(&(G->data)))); }
    | '?' ( '<<' | '«' ) - f1:exponentiation_expr { $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children1(&(G->data), PVIP_NODE_UNARY_BOOLEAN, p6_topicvar(&(G->data)))); }
    |     '+' ![+^] - f1:symbolic_unary { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_UNARY_PLUS, f1); }
    | '-' ![->] - f1:symbolic_unary { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_UNARY_MINUS, f1); }
    | '!' !'!!' - f1:symbolic_unary { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_NOT, f1); }
    | '+^' - f1:symbolic_unary { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_UNARY_BITWISE_NEGATION, f1); }
    | '~' !'~' - f1:symbolic_unary { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_STRINGIFY, f1); }
    | '?' ![|&?] - f1:symbolic_unary { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_UNARY_BOOLEAN, f1); }
    | '^' ![.^] - f1:symbolic_unary { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_UNARY_UPTO, f1); }
    | '|' !'|' - f1:symbolic_unary { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_UNARY_FLATTEN_OBJECT, f1); }
    | exponentiation_expr

exponentiation_expr =
    f1:autoincrement_expr (
        - '**' - f2:signed_exponent {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_POW, f1, f2);
            f1=$$;
        }
    )* {
        $$=f1;
    }

# the exponent of ** takes a leading sign (2 ** -1) and ** is right
# associative (2 ** 3 ** 2 == 2 ** (3 ** 2))
signed_exponent =
      '-' - f:signed_exponent { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_UNARY_MINUS, f); }
    | '+' - f:signed_exponent { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_UNARY_PLUS, f); }
    | f1:autoincrement_expr ( - '**' - f2:signed_exponent {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_POW, f1, f2);
        f1=$$;
    } )* { $$=f1; }

# ++, -- is not supported yet
autoincrement_expr =
      # ++$ / --$: the anonymous state variable
      '++' '$' ![-A-Za-z0-9_^.!*?:<({\[/@%$&=] { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_PREINC, PVIP_node_new_children2(&(G->data), PVIP_NODE_STATE, p6_anon_param(&(G->data), '$'), PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 1))); }
    | '++' &( 'state' ws ) v:named_unary_expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_PREINC, v); }
    | '--' '$' ![-A-Za-z0-9_^.!*?:<({\[/@%$&=] { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_PREDEC, PVIP_node_new_children2(&(G->data), PVIP_NODE_STATE, p6_anon_param(&(G->data), '$'), PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 1))); }
    | '++⚛' v:method_postfix_expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_PREINC, v); }
    | '--⚛' v:method_postfix_expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_PREDEC, v); }
    | '⚛' &[$@] v:method_postfix_expr { $$ = v; }
    | '++' v:method_postfix_expr < supdigits > { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_POW, PVIP_node_new_children1(&(G->data), PVIP_NODE_PREINC, v), PVIP_node_new_int(&(G->data), PVIP_NODE_INT, p6_supint(yytext, yyleng))); }
    | '++' v:method_postfix_expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_PREINC, v); }   # ++$x, ++@a[1], ++%h<k>
    | '--' v:method_postfix_expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_PREDEC, v); }
    | n:method_postfix_expr (
        '⚛++' { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_POSTINC, n); }   # the atomic forms: p2 has one thread
        | '⚛--' { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_POSTDEC, n); }
        | '.'? '++' { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_POSTINC, n); }
        | '.'? '--' { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_POSTDEC, n); }
        | < supdigits > { o = PVIP_node_new_int(&(G->data), PVIP_NODE_INT, p6_supint(yytext, yyleng)); } '(' - a:expr - ')' { /* *²(3) */
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_children2(&(G->data), PVIP_NODE_POW, n, o), PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, a)); }
        | &{0} o:ident
        | < supdigits > { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_POW, n, PVIP_node_new_int(&(G->data), PVIP_NODE_INT, p6_supint(yytext, yyleng))); }
        | '' { $$=n; }
    )

# x², 2¹⁰, 10⁻¹
supdigits = '⁻'? ( '⁰' | '¹' | '²' | '³' | '⁴' | '⁵' | '⁶' | '⁷' | '⁸' | '⁹' )+

# :exists / :!exists / :delete after a subscript
subadv = { o=NULL; } (
        < ':' '!'? ( 'exists' | 'delete' | 'kv' | 'k' | 'v' | 'p' ) ![-A-Za-z0-9_] ( '(' [^)$@]* ')' | !'(' ) > { o = p6_advadd(&(G->data), o, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng)); }
        # :$delete, :delete($x): known at run time
        | ':$' < ( 'exists' | 'delete' | 'kv' | 'k' | 'v' | 'p' ) > ![-A-Za-z0-9_] { o = p6_advadd(&(G->data), o, p6_advdyn(&(G->data), PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng), NULL)); }
        | ':' < ( 'exists' | 'delete' | 'kv' | 'k' | 'v' | 'p' ) > { n = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); } '(' - v:expr - ')' { o = p6_advadd(&(G->data), o, p6_advdyn(&(G->data), n, v)); }
        | &{0} ( o:ident | n:ident )
    )+ { $$ = o; }

# 0; 1, 2; *  the dimensions of a subscript, || LIST: computed ones
multidx = '||' - e:expr { $$ = e; }
    | a:expr { a = PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, a); } ( - ';' - b:expr { PVIP_node_push_child(a, b); } )+ { $$ = a; }

method_postfix_expr =
          f1:term { $$=f1; } (
              '\\' ws - &( [.({<\[] | '++' | '--' )
            | '\\' &( [.({<\[] | '++' | '--' )
            | ( '\\' ws - )? '.\\' ws - &'('
            | '.'? ( '>>' | '»' ) '.'? op:upostfix { $$ = p6_hypermap(&(G->data), f1, op); f1=$$; }
            | '.'? op:upostfix { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, op, PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, f1)); f1=$$; }
            | '.'? '{' - k:expr - '}' a:subadv { $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_SUBADV, f1, k, a); f1=$$; }
            | '.'? '<' - k:atkey_key - '>' a:subadv { $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_SUBADV, f1, k, a); f1=$$; }
            | '.'? '[' - k:multidx - ']' { a = NULL; } a:subadv? { $$ = p6_multinode(&(G->data), f1, k, a, 0); f1=$$; }
            | '.'? '{' - k:multidx - '}' { a = NULL; } a:subadv? { $$ = p6_multinode(&(G->data), f1, k, a, 1); f1=$$; }
            # @a[], %h{}: the zen slice, the thing itself
            | '.'? ( '[' - ']' | '{' - '}' | '<' - '>' ) a:subadv { $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_SUBADV, f1, PVIP_node_new_children(&(G->data), PVIP_NODE_WHATEVER), a); f1=$$; }
            | '.'? ( '[' - ']' | '{' - '}' | '<>' )
            | '.'? '[' - k:expr - ']' a:subadv { $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_SUBADV, f1, k, a); f1=$$; }
            | '.'? '{' - k:expr - '}' { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_ATKEY, f1, k); f1=$$; }
            | '.'? '<' - k:atkey_key - '>' {  $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_ATKEY, f1, k); f1=$$; }
            | '.' ( '>>' | '»' ) f2:ident { f3 = NULL; } f3:paren_args? {
                /* @a.»m(args) / @a.>>m: @a.map({ $_.m(args) }) -- the Raku
                 * hyper form is a dot THEN the »/>>, then the method name */
                PVIPNode *topic = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "$_", 2);
                PVIPNode *call = f3 ? PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, topic, f2, f3)
                                    : PVIP_node_new_children2(&(G->data), PVIP_NODE_METHODCALL, topic, f2);
                $$ = p6_hypermap(&(G->data), f1, call); f1=$$;
            }
            # @a».?&f, ».+$code, ».*"name"(), ».Class::name: with + and * the results are lists
            | '.'? ( '>>' | '»' ) '.' &( [?+*] | '$' | ident '::' ) < [?+*]? > { f4 = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); f3 = NULL; } (
                  '&' f2:ident f3:paren_args? { f2 = p6_ampcall(&(G->data), p6_topicvar(&(G->data)), f2, f3); }
                | f2:scalar f3:paren_args? { f2 = p6_ampcall(&(G->data), p6_topicvar(&(G->data)), f2, f3); }
                | f2:string f3:paren_args { f2 = PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, p6_topicvar(&(G->data)), f2, f3); }
                | ( [A-Z] [A-Za-z0-9]* '::' )* f2:ident f3:paren_args? { f2 = PVIP_node_new_children3(&(G->data), PVIP_NODE_SAFE_METHODCALL, p6_topicvar(&(G->data)), f2, MAYBE(f3)); }
              ) { f2 = p6_hypermap(&(G->data), f1, f2); if (f4->pv->len && f4->pv->buf[0] != '?') f2 = p6_hypermap(&(G->data), f2, PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, p6_topicvar(&(G->data)))); $$ = f1 = f2; }
            | '.'? ( '>>' | '»' ) '.' f2:ident ':' ![:] ws+ f3:bare_args { $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, p6_topicvar(&(G->data)), f2, f3)); f1=$$; }
            | '.'? ( '>>' | '»' ) '.' f2:ident { f3 = NULL; } f3:paren_args? {
                /* @a>>.m(args) / @a».m: the alternate hyper form (>>/» BEFORE
                 * the dot). Same AST as the .» / .>> form above. */
                PVIPNode *topic = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "$_", 2);
                PVIPNode *call = f3 ? PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, topic, f2, f3)
                                    : PVIP_node_new_children2(&(G->data), PVIP_NODE_METHODCALL, topic, f2);
                $$ = p6_hypermap(&(G->data), f1, call); f1=$$;
            }
            # x.&f: args
            | '.&' f2:ident ':' ![:<] ws+ f3:bare_args { $$ = p6_ampcall(&(G->data), f1, f2, f3); f1=$$; }
            # x.&f(args), x.&{ .. }(args), x.&(EXPR)(args): the call f(x, args); with >> for every element
            | '.&' < [!.] [a-zA-Z_] [-a-zA-Z0-9_]* > { f3 = NULL; f2 = PVIP_node_new_string(&(G->data), PVIP_NODE_ATTRIBUTE_VARIABLE, "&", 1); f2 = PVIP_node_append_string(&(G->data), f2, yytext, yyleng); } f3:paren_args? {
                $$ = p6_ampcall(&(G->data), f1, f2, f3); f1=$$; }
            | '.&' ( f2:ident | b:block_core { f2 = PVIP_node_new_children1(&(G->data), PVIP_NODE_LAMBDA, b); } | '(' - f2:expr - ')' ) { f3 = NULL; } f3:paren_args? {
                $$ = p6_ampcall(&(G->data), f1, f2, f3); f1=$$; }
            | '.'? ( '>>' | '»' ) '.&' ( f2:ident | b:block_core { f2 = PVIP_node_new_children1(&(G->data), PVIP_NODE_LAMBDA, b); } | '(' - f2:expr - ')' ) { f3 = NULL; } f3:paren_args? {
                $$ = p6_hypermap(&(G->data), f1, p6_ampcall(&(G->data), p6_topicvar(&(G->data)), f2, f3)); f1=$$; }
            # @a>>++, @a>>--: every element is replaced
            | '.'? ( '>>' | '»' ) ( '\\' ws* )? '.'? ( '++' { f2 = PVIP_node_new_children2(&(G->data), PVIP_NODE_ADD, p6_topicvar(&(G->data)), PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 1)); }
                              | '--' { f2 = PVIP_node_new_children2(&(G->data), PVIP_NODE_SUB, p6_topicvar(&(G->data)), PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 1)); } ) {
                $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LIST_ASSIGNMENT, f1->type == PVIP_NODE_LIST_ASSIGNMENT ? f1->children.nodes[0] : f1, p6_hypermap(&(G->data), f1, f2));
                if (f1->type == PVIP_NODE_VARIABLE) $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_old", 6), PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, f1, $$)); /* the values before */
                f1=$$; }
            # (EXPR)i, 3\i, Inf\i: an imaginary number
            | ( '\\i' | &{ p6_after_close(G) } 'i' ) ![-a-zA-Z0-9_'(] { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6x_ipost", 9), PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, f1)); f1=$$; }
            | '.'? ( '>>' | '»' ) 'i' ![-a-zA-Z0-9_'(] { $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6x_ipost", 9), PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, p6_topicvar(&(G->data))))); f1=$$; }
            | ( '>>' | '»' ) < supdigits > { $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children2(&(G->data), PVIP_NODE_POW, p6_topicvar(&(G->data)), PVIP_node_new_int(&(G->data), PVIP_NODE_INT, p6_supint(yytext, yyleng)))); f1=$$; }
            | '.'? ( '>>' | '»' ) '.'? f3:paren_args { $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, p6_topicvar(&(G->data)), f3)); f1=$$; }
            | '.'? ( '>>' | '»' ) '.' f2:string f3:paren_args { $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, p6_topicvar(&(G->data)), f2, f3)); f1=$$; }
            | '.'? ( '>>' | '»' ) '.^' f2:ident { f3 = NULL; } f3:paren_args? { $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children3(&(G->data), PVIP_NODE_META_METHOD_CALL, p6_topicvar(&(G->data)), f2, MAYBE(f3))); f1=$$; }
            | '.'? ( '>>' | '»' ) '.?' f2:ident { f3 = NULL; } f3:paren_args? { $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children3(&(G->data), PVIP_NODE_SAFE_METHODCALL, p6_topicvar(&(G->data)), f2, MAYBE(f3))); f1=$$; }
            # @a»[0], @a>>.[0], @a»<k>, @a»{$k}: the element of every element
            | '.'? ( '>>' | '»' ) '.'? '[' - k:multidx - ']' { $$ = p6_hypermap(&(G->data), f1, p6_multinode(&(G->data), p6_topicvar(&(G->data)), k, NULL, 0)); f1=$$; }
            | '.'? ( '>>' | '»' ) '.'? '[' - f2:expr - ']' {
                $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children2(&(G->data), PVIP_NODE_ATPOS, p6_topicvar(&(G->data)), f2)); f1=$$; }
            | '.'? ( '>>' | '»' ) '.'? '<' - k:atkey_key - '>' {
                $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children2(&(G->data), PVIP_NODE_ATKEY, p6_topicvar(&(G->data)), k)); f1=$$; }
            | '.'? ( '>>' | '»' ) '.'? '{' - k:expr - '}' {
                $$ = p6_hypermap(&(G->data), f1, PVIP_node_new_children2(&(G->data), PVIP_NODE_ATKEY, p6_topicvar(&(G->data)), k)); f1=$$; }
            | '.?' f2:ident { f3 = NULL; } f3:paren_args? {
                /* $x.?m(args): the method if the invocant has one, else Nil */
                $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_SAFE_METHODCALL, f1, f2, MAYBE(f3));
                f1=$$;
            }
            # x.+m, x.*m: every method m of the class and its parents, a list (one here)
            | '.' [+*] f2:ident { f3 = NULL; } f3:paren_args? {
                $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_ARRAY, PVIP_node_new_children3(&(G->data), PVIP_NODE_SAFE_METHODCALL, f1, f2, MAYBE(f3))); f1=$$; }
            # x.$code(args): code(x, args)
            | '.' &'$' f2:scalar { f3 = NULL; } f3:paren_args? { $$ = p6_ampcall(&(G->data), f1, f2, f3); f1=$$; }
            | '.^' f2:ident ':' ![:] ws+ f3:bare_args { $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_META_METHOD_CALL, f1, f2, f3); f1=$$; }
            | '.^' f2:ident { f3 = NULL; } f3:paren_args? {
                $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_META_METHOD_CALL, f1, f2, MAYBE(f3));
                f1=$$;
            }
            | '.'? '[' - f2:expr - ']' {
                $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_ATPOS, f1, f2);
                f1=$$;
            }
            | '.' f2:ident ws+ ':' &'{' b:block_core {
                $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, f1, f2, PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, PVIP_node_new_children1(&(G->data), PVIP_NODE_LAMBDA, b))); f1=$$; }
            | '.' f2:ident f3:paren_args ':' ![:] ws+ f4:bare_args { int ai; /* .doit(1): 2, 3 */
                for (ai = 0; ai < (int)f4->children.size; ai++) PVIP_node_push_child(f3, f4->children.nodes[ai]);
                $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, f1, f2, f3); f1=$$; }
            | '.' f2:ident '(' - ')' - ':' - b:block {
                /* .first():{ ... } == .first({ ... }): the adverbial block is
                 * the first argument (Raku's adverbial-block method call).
                 * MUST come before the '.' f2:ident ( paren_args ) alternative
                 * below, whose empty-paren alternative would eat '.first()' and
                 * leave the ':...' dangling. */
                $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, f1, f2,
                       PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, b));
                f1=$$;
            }
            | '.' f2:ident (
                ':' - f3:bare_args {
                    /* @*INC.push: '/etc' */
                    $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, f1, f2, f3);
                    f1=$$;
                }
                | f3:paren_args {
                    $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, f1, f2, f3);
                    f1=$$;
                }
            )
            | '.' f2:ident { $$=PVIP_node_new_children2(&(G->data), PVIP_NODE_METHODCALL, f1, f2); f1=$$; }
            | f2:privname { f3 = NULL; } f3:paren_args? {
                /* self!m(args): a private method, the method named "!m" */
                $$ = f3 ? PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, f1, f2, f3) : PVIP_node_new_children2(&(G->data), PVIP_NODE_METHODCALL, f1, f2);
                f1=$$;
            }
            | '.' f2:string f3:paren_args {
                /* Rakudo says "Quoted method name requires parenthesized arguments" */
                $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, f1, f2, f3);
                f1=$$;
            }
            | '.'? a:paren_args { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, f1, a); f1=$$; }
          )*

atkey_key = < [^>]+ > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
# !name: a private method (declared `method !name`, called `self!name`)
privname = '!' < [a-zA-Z_] [a-zA-Z0-9_]* ( '-' [a-zA-Z_] [a-zA-Z0-9_]* )* > {
    char pb[128];
    int pn = snprintf(pb, sizeof pb, "!%.*s", yyleng, yytext);
    $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, pb, pn);
}

term = 
    loopctl
    | '{{{' - e:expr - '}}}' { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_UNQUOTE, e); }
    # $.a: 40, 2
    | &( '$.' ) v:attr_vars ':' ![:] ws+ a:bare_args { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, v, a); }
    # $++, $--, $ = EXPR, $ ~= EXPR: the anonymous state variable (each one is its own)
    | '$' &( '++' | '--' | - ( '=' ![=>] | ( '**' | '//' | '||' | '&&' | [-+~*/%|&^] ) '=' ) ) {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_STATE, p6_anon_param(&(G->data), '$'), PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 1)); }
    # $[1, 2], $@a, $%h: the itemized list, array, hash (an item is the value itself here)
    | '$' &'[' a:array { $$ = a; }
    | '$' &'{' a:hash { $$ = a; }
    | < [$@%] > &( - [,);}] ) { $$ = p6_anon_param(&(G->data), yytext[0]); }   # my ($a, $, $b)
    | '*' < [@%] > &( - [,)] ) { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_VARGS, p6_anon_param(&(G->data), yytext[0])); }   # my ($a, *@)
    | < [@%] > ws+ '=' ![=>~] - e:list_prefix_expr { $$ = e; }   # @ = LIST: its value
    | '$' &[@%] v:variable { $$ = v; }
    | ( 'BEGIN' | 'INIT' | 'CHECK' ) ws+ !'{' b:expr { $$ = b; }
    | ( 'BEGIN' | 'INIT' | 'CHECK' ) ![-a-zA-Z0-9_] - b:block { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_DO_EXPR, b); }
    | ( 'eager' | 'lazy' | 'hyper' | 'race' | 'sink' ) ws+ b:for_stmt { $$ = p6_do_stmt(&(G->data), b); }
    | 'gather' ws+ ( b:for_stmt | b:while_stmt | b:loop_stmt | b:if_stmt | b:given_stmt ) {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "gather", 6), PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS,
               PVIP_node_new_children1(&(G->data), PVIP_NODE_LAMBDA, PVIP_node_new_children1(&(G->data), PVIP_NODE_BLOCK, PVIP_node_new_children1(&(G->data), PVIP_NODE_STATEMENTS, b))))); }
    | 'try' ws+ ( b:for_stmt | b:given_stmt | b:if_stmt | b:while_stmt ) { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_TRY, PVIP_node_new_children1(&(G->data), PVIP_NODE_BLOCK, PVIP_node_new_children1(&(G->data), PVIP_NODE_STATEMENTS, b))); }
    | 'gather' ws+ !'{' b:item_assignment_expr {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "gather", 6), PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS,
               PVIP_node_new_children1(&(G->data), PVIP_NODE_LAMBDA, PVIP_node_new_children1(&(G->data), PVIP_NODE_BLOCK, PVIP_node_new_children1(&(G->data), PVIP_NODE_STATEMENTS, b))))); }
    | 'not' '(' - e:expr - ')' { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_NOT, e); }
    | 'so' '(' - e:expr - ')' { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_SO, e); }
    | 'quasi' ![-a-zA-Z0-9_] - b:block { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_QUASI, b); }
    # do BLOCK / do if COND { .. } else { .. } / do unless ..: the value of the block, or of the statement
    | 'do' ![-a-zA-Z0-9_] - b:block { p6_tailwhen(&(G->data), b); $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_DO_EXPR, b); }
    | 'do' ![-a-zA-Z0-9_] - b:if_stmt { $$ = p6_do_stmt(&(G->data), b); }
    | '(' - b:if_stmt - ')' { $$ = p6_do_stmt(&(G->data), b); } # (if C { .. }) as a value
    | '(' - < [A-Z]+ > ':' ws+ b:for_stmt - ')' { $$ = p6_do_stmt(&(G->data), b); }
    | '(' - &( ( 'for' | 'given' | 'while' | 'until' ) ![-A-Za-z0-9_] ) ( b:for_stmt | b:given_stmt | b:while_stmt ) - ')' { $$ = p6_do_stmt(&(G->data), b); }
    | '(' - b:unless_stmt - ')' { $$ = p6_do_stmt(&(G->data), b); }
    | 'do' ![-a-zA-Z0-9_] - b:for_stmt { $$ = p6_do_stmt(&(G->data), b); }
    | 'do' ![-a-zA-Z0-9_] - b:given_stmt { $$ = p6_do_stmt(&(G->data), b); }
    | 'do' ![-a-zA-Z0-9_] - b:while_stmt { $$ = p6_do_stmt(&(G->data), b); }
    | 'do' ![-a-zA-Z0-9_] - b:unless_stmt { $$ = p6_do_stmt(&(G->data), b); }
    | 'do' ![-a-zA-Z0-9_] - b:loop_stmt { $$ = p6_do_stmt(&(G->data), b); }
    | 'do' ws+ b:item_assignment_expr { $$ = b; }
    | complex
    | '<' < ( [-+]? ( [0-9_]+ ( '.' [0-9]+ )? | '.' [0-9]+ | 'Inf' | 'NaN' ) ( [eE] [-+]? [0-9]+ )? )? [-+]? ( ( [0-9_]+ ( '.' [0-9]+ )? | '.' [0-9]+ ) ( [eE] [-+]? [0-9]+ )? | ( 'Inf' | 'NaN' ) '\\' ) 'i' > '>' { /* <1+2i> */
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6x_lit", 7), PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng))); }
    | 'v' < [0-9]+ ( '.' ( '*' | [A-Za-z0-9_]+ ) )* '+'? > ![-A-Za-z0-9_(] !( ws* '=>' ) {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_version", 10),
                                     PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng))); }
    | 'i' ![-A-Za-z0-9_'(:] !( ws* '=>' ) &{ p6_i_term() } { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_COMPLEX, "1", 1); }
    | integer
    | path
    | dec_number
    | vulgar
    | string
    # ( EXPR ) and (EXPR if|unless|with|without COND): the expression is parsed once (one alternative per
    # modifier re-parsed it, exponential in the nesting depth of parentheses)
    | { pc_if=NULL; pc_unless=NULL; pc_with=NULL; pc_without=NULL; pc_for=NULL; pc_given=NULL; } '(' - e:expr - (
          'if' ![-a-zA-Z0-9_] - pc_if:expr - ( 'for' ![-a-zA-Z0-9_] - pc_for:expr - )?
        | 'for' ![-a-zA-Z0-9_] - pc_for:expr -
        | 'given' ![-a-zA-Z0-9_] - pc_given:expr -
        | 'unless' ![-a-zA-Z0-9_] - pc_unless:expr -
        | 'with' ![-a-zA-Z0-9_] - pc_with:expr -
        | 'without' ![-a-zA-Z0-9_] - pc_without:expr -
        | ( ';' - f:expr - { e = p6_semi(&(G->data), e, f); } )+ )? ')' {
        if (pc_if) $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_IF_EXPR, pc_if, e);
        if (pc_for || pc_given) {
            PVIPNode *fb = PVIP_node_new_children1(&(G->data), PVIP_NODE_BLOCK, PVIP_node_new_children1(&(G->data), PVIP_NODE_STATEMENTS, pc_if ? $$ : e));
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FOR, pc_for ? pc_for : PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, pc_given), fb);
            if (pc_given) $$->line_number |= PVIP_IS_WHEN;
            $$ = p6_do_stmt(&(G->data), $$);
        } else if (pc_if) ;
        else if (pc_unless) $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_UNLESS_EXPR, pc_unless, e);
        else if (pc_with) $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_WITH_EXPR, pc_with, e);
        else if (pc_without) $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_WITHOUT_EXPR, pc_without, e);
        else { if (e->type == PVIP_NODE_LIST) e->line_number |= PVIP_PAREN_LIST; $$ = e; } }
    # ::('Name'), ::($name): the class of that name; $::('x'), &::('f'): the global variable or function
    # Day::<Mon>, Day::.keys: the symbols of a package (the values of an enum)
    | < [A-Za-z_] [A-Za-z0-9_]* ( '::' [A-Za-z_] [A-Za-z0-9_]* )* > '::' ![A-Za-z_(?] { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_stash", 8), PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, yytext, yyleng))); }
    # $A::($b)::c, $::($b)::c: the variable c of a package with a computed name
    | t:indirect_sigil u:indirect_pre '::(' - e:expr - ')' f:indirect_post { $$ = p6_indirect_node(&(G->data), t, u, e, f); }
    | t:indirect_sigil '::'? u:ident '::(' - e:expr - ')' f:indirect_post { $$ = p6_indirect_node(&(G->data), t, u, e, f); }
    | '::(' - e:expr - ')' { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_indirect", 11), PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, e)); }
    | < [$@%&] > '::(' - e:expr - ')' { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_indirect", 11), PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, e, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng))); }
    | variable
    | array
    | ( ( 'my' | 'our' ) ws+ )? c:class { $$ = c; }   # my class X {}.new
    | role
    | funcall
    # <a b>: one item in a list, <a b>, <c d> has two; <a> is the string
    | w:qw { if (w->type == PVIP_NODE_LIST && w->children.size == 1) $$ = w->children.nodes[0];
             else { if (w->type == PVIP_NODE_LIST) w->line_number |= PVIP_PAREN_LIST; $$ = w; } }
    | hash
    | lambda
    | it_method
    | enum
    | 'pi' ![-a-zA-Z0-9_] { $$ = CHILDREN(PVIP_NODE_PI); }
    | ( '∞' | 'Inf' ![-A-Za-z0-9_] ) { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "Inf", 3); }
    | 'NaN' ![-A-Za-z0-9_] { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "NaN", 3); }
    # %$h: the hash a scalar holds
    | '%' v:scalar { $$ = v; }
    # `...` / `!!!` / `???` as a statement or the operand of try: stub code, it dies when it is run
    | < ( '!!!' | '???' | '...' ) > ws+ { o = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); } &[^;})] e:item_assignment_expr {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_stubmsg", 10), PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, o, e)); }
    | &{0} o:ident
    | ( '...' | '!!!' | '???' ) &( - ( '}' | ';' | !. ) ) {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "die", 3),
               PVIP_node_new_children1(&(G->data), PVIP_NODE_ARGS, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "Stub code executed", 18))); }
    | !termname 'e' ![-a-zA-Z0-9_(] { $$ = CHILDREN(PVIP_NODE_E); }
    | 'try' ws - b:block { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_TRY, b); }
    | 'try' ws+ b:expr { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_TRY, b); }
    | subst_lit
    | perl5_regexp
    | 'm:P5/./' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_NOP); }
    | regexp_q
    | regexp
    | ( 'Bool::' )? 'True' ![-a-zA-Z0-9] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TRUE); }
    | ( 'Bool::' )? 'False' ![-a-zA-Z0-9] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_FALSE); }
    | !reserved ident
    | < 'class' > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, yytext, yyleng); }
    | pair
    | '\\' t:term { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_REF, t); }
    | '(' - ')' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_LIST); }
    | funcref
    | < '$~' [A-Za-z] [A-Za-z0-9]* > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_SLANGS, yytext, yyleng); }
    | '**' &( - [,)\]}~] ) { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "**", 2); } # HyperWhatever
    | '*' ![*=] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_WHATEVER); }
    | attr_vars
    # 'rand' is resreved word.
    | 'rand' ![-a-zA-Z0-9] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_RAND); }
    | 'now' ![-a-zA-Z0-9] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_NOW); }
    | 'time' ![-a-zA-Z0-9] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TIME); }
    | '$(' - e:mod_for - ')' { $$ = e; }
    | '$(' - e:semi_lists - ')' { $$ = e; }
    | '$(' - s:statement - e:statementlist - ')' { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_DO_EXPR, PVIP_node_new_children1(&(G->data), PVIP_NODE_BLOCK, PVIP_node_new_children2(&(G->data), PVIP_NODE_STATEMENTS, s, e))); }
    | { e=NULL; } '$(' - ( e:expr - )? ')' { $$ = CHILDREN1(PVIP_NODE_CONTEXTUALIZER_SCALAR, MAYBE(e)); }
    | { e=NULL; } '@(' - ( e:expr - )? ')' { $$ = CHILDREN1(PVIP_NODE_CONTEXTUALIZER_ARRAY,  MAYBE(e)); }
    | { e=NULL; } '%(' - ( e:expr - )? ')' { $$ = CHILDREN1(PVIP_NODE_CONTEXTUALIZER_HASH,   MAYBE(e)); }

enum =
    'enum' { i=NULL; } ws+ ( '::' ![A-Za-z_] - | !'is' i:ident - | &[(<] | &'«' | &'is' ) tr:sub_traits - e:enum_list {
        $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_ENUM, MAYBE(i), e, p6_trait_export(&(G->data), tr));
    }
enum_list =
    '<<' - e:enum_words - '>>' { $$ = e; }
    | '«' - e:enum_words - '»' { $$ = e; }
    | qw
    | '(' - ')' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_LIST); }
    | '(' - e:expr - ( ',' - )? ')' { $$ = e; }
    | variable
# <<a b :c<3>>>: words and colon pairs
enum_words =
    a:enum_word { a = PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, a); }
    ( ws+ b:enum_word { PVIP_node_push_child(a, b); } )* { $$ = a; }
enum_word =
    &':' pair
    | < ( !'>>' !'»' [^ \t\n] )+ > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }

path =
    'qp{' { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_PATH, "", 0); } (
        < [^}] + > { PVIP_node_append_string(&(G->data), $$, yytext, yyleng); }
        | esc "}" { PVIP_node_append_string(&(G->data), $$, "/", 1); }
    )+ '}'

# &[op]: the infix operator as a sub; &name: a sub
funcref = '&[' < [^\]]+ > ']' { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_INFIXREF, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng)); }
# &f: the code variable f (a parameter `&f`, `my &f = ..`, a sub `f`)
    | 'CORE::<&' i:ident '>' { char fb[128]; int fl = snprintf(fb, sizeof fb, "&%.*s", (int)i->pv->len, i->pv->buf); $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, fb, fl); }
    | '&' < ( '*' | '^' | '?' ) varname > { char fb[128]; int fl = snprintf(fb, sizeof fb, "$%.*s", yyleng, yytext); $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, fb, fl); }
    | '&' ( i:opname | i:ident ) { char fb[128]; int fl = snprintf(fb, sizeof fb, "&%.*s", (int)i->pv->len, i->pv->buf); $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, fb, fl); }

twvars =
    &( [$@%] '*' varname ws* ':'? '=' ![=:>] ) v:dyn_var { $$ = v; }
    | '$?LINE' { $$ = PVIP_node_new_int(&(G->data), PVIP_NODE_INT, G->data.line_number); }
    | '$?FILE' { const char *_fn = pvip_get_filename(G->data.pvip); $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, _fn ? _fn : "", _fn ? strlen(_fn) : 0); }
    | '$*OUT' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_STDOUT); }
    | '$*ERR' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_STDERR); }
    | '@*ARGS' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_CLARGS); }
    | '@*INC' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_INC); }
    | '$*VM' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_VM); }
    | ( '$?PACKAGE' | '::?PACKAGE' ) ![-a-zA-Z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_PACKAGE); }
    | '::?ROLE' ![-a-zA-Z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_CLASS); }
    | '::?MODULE' ![-a-zA-Z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_MODULE); }
    | ( '$?CLASS' | '::?CLASS' ) ![-a-zA-Z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_CLASS); }
    | '$?MODULE' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_MODULE); }
    | '$*OSVER' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_OSVER); }
    | '$?OSVER' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_OSVER); }
    | '$*OS' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_OS); }
    | '$?DISTRO' ![-A-Za-z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_DISTRO); }
    | '$?VM' ![-A-Za-z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_VM); }
    | '$?BITS' ![-A-Za-z0-9_] { $$ = PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 64); }
    | '$?TABSTOP' ![-A-Za-z0-9_] { $$ = PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 8); }
    | '$?ROLE' ![-A-Za-z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_CLASS); }
    | '$?' < ( 'KERNEL' | 'PERL' | 'RAKU' ) > ![-A-Za-z0-9_] { char vb[24]; int vl = snprintf(vb, sizeof vb, "$*%.*s", yyleng, yytext); $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, vb, vl); }
    | '$?OS' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_OS); }
    | '$*DISTRO' ![-A-Za-z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_DISTRO); }
    | '$*EXECUTABLE' ![-A-Za-z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_EXECUTABLE); }
    | '$*PID' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_PID); }
    | '$*PERLVER' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_PERLVER); }
    | '$?PERLVER' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_PERLVER); }
    | '$*CWD' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_CWD); }
    | '$*EXECUTABLE_NAME' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_EXECUTABLE_NAME); }
    | '$*PROGRAM-NAME' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_PROGRAM_NAME); }
    | '$*PROGRAM' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_PROGRAM); }
    | '&?ROUTINE' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_ROUTINE); }
    | '%*ENV' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_ENV); }
    | 'my' ws+ v:variable !( - ( '=' | ':=' | '.=' ) ) { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_MY, NOP(), v); }
    | '$^a' ![a-zA-Z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_A); }
    | '$^b' ![a-zA-Z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_B); }
    | '$^c' ![a-zA-Z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_C); }
# $^x: a placeholder parameter, the variable $x of the block
    | < [$@%] '^' [a-zA-Z_] [a-zA-Z0-9_]* > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, yytext, yyleng); }
    | '$*TMPDIR' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_TW_TMPDIR); }
    | < '$*' varname > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, yytext, yyleng); }
    | < '@*' varname > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, yytext, yyleng); }
    | < '%*' varname > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, yytext, yyleng); }

reserved = 'ff' 'f'? ![-A-Za-z0-9_(]
    | ( 'gather' | 'eager' | 'lazy' | 'hyper' | 'race' | 'sink' | 'try' | 'do' ) ws+ ( 'for' | 'given' | 'if' | 'while' | 'until' | 'loop' | 'unless' | 'with' | 'without' ) ![-A-Za-z0-9_]
    | !termname ( 'notandthen' | 'eqv' | 'minmax' | 'leg' | 'INIT' | 'CHECK' |  'loop' | 'do' | 'state' | 'but' | 'Inf' | 'NaN' | 'quasi' | 'macro' | 'True' | 'False' | 'pi' | 'my' | 'our' | 'until' | 'while' | 'unless' | 'if' | 'elsif' | 'else' | 'role' | 'class' | 'grammar' | 'token' | 'rule' | 'regex' | 'try' | 'has' | 'sub' | 'cmp' | 'enum' | 'e' | 'time' | 'now' | 'rand' | 'END' | 'BEGIN' | 'Z' | 'so' | 'not' | 'andthen' | 'without' | 'with' | 'given' | 'and' | 'orelse' | 'or' | 'xor' ) ![-A-Za-z0-9_]

grammar_stmt =
    'grammar' ws+ n:ident ws+ 'is' ws+ p:ident - '{' - r:grammar_rules - '}' {
        $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_GRAMMAR, n, r, p);
    }
    | 'grammar' ws+ n:ident ( - ( 'does' | 'is' ) ws+ is_item )* - '{' - r:grammar_rules - '}' {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_GRAMMAR, n, r);
    }

grammar_rules =
    r:grammar_rule {
        $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, r);
        r = $$;
    }
    ( - r1:grammar_rule { PVIP_node_push_child(r, r1); } )*
    { $$ = r; }
    | { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_LIST); }

grammar_rule =
    'proto' ws+ k:grammar_rule_kind ws+ n:grammar_rule_name - '{' - ( !'}' . )* '}' - ';'? {
        /* proto token op: only declares the alternatives op:sym */
        PVIP_node_change_type(k, PVIP_NODE_IDENT);
        $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_GRAMMAR_RULE, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "proto", 5), n,
              PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "", 0));
    }
    | enum - ';'?
    | ( 'my' ws+ )? k:grammar_rule_kind ws+ n:grammar_rule_name ( '(' [^)]* ')' )? - '{' b:rx_body '}' - ';'? {
        $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_GRAMMAR_RULE, k, n, b);
    }

grammar_rule_name =
    < [A-Za-z_] ( [-A-Za-z0-9_] | "'" [A-Za-z] )* ( ':' ( 'sym' )? ( '<' ( !'>' . )* '>' | '«' ( !'»' . )* '»' ) )? > {
        $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, yytext, yyleng);
    }

grammar_rule_kind =
    < ( 'token' | 'rule' | 'regex' ) > ![-A-Za-z0-9_] {
        $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, yytext, yyleng);
    }

# the body of a class or role: a block that may be followed by a method call (class { .. }.new)
pkg_block =
    { ENTER; s=NULL; } '{' - s:statementlist? - '}' {
        $$ = s ? PVIP_node_new_children1(&(G->data), PVIP_NODE_BLOCK, s) : PVIP_node_new_children(&(G->data), PVIP_NODE_BLOCK);
        LEAVE;
    }

role =
    { is=NULL; } 'role' ws+ i:ident ( - '[' - params? - ']' )? - is:is_does_list? - b:pkg_block {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_ROLE, i, b);
        if (is) PVIP_node_push_child($$, is); }
    | 'role' - &'{' b:pkg_block { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_ROLE, NOP(), b); }   # an anonymous role

# TODO optimizable
class =
    'augment' ws+ c:class_declare { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_AUGMENT, c); }
    | class_declare

indirect_sigil = < [$@%&] > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
indirect_pre = < '' > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "", 0); }
indirect_post = < ( '::' [A-Za-z_] ( [A-Za-z0-9_] | '-' [A-Za-z_] )* )* > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }

class_declare =
    { i=NULL; is=NULL; } 'class'  (
        ws+ i:ident
        | ws* '::' &( - [{id] )
    )? - is:is_does_list? - b:pkg_block {
        $$ = PVIP_node_new_children3(&(G->data), 
            PVIP_NODE_CLASS,
            MAYBE(i),
            MAYBE(is),
            b
        );
    }

# XXX Bad Code
is_does_list =
    ( 'is' | 'hides' ) ws+ a:is_item { a=PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, a); } (
        - ( 'is' | 'hides' ) ws+ b:is_item { PVIP_node_push_child(a, b); }
        | - 'does' ws+ b:ident role_args { PVIP_node_push_child(a, PVIP_node_new_children1(&(G->data), PVIP_NODE_DOES, b)); }
    )* { $$=a; }
    | 'does' ws+ a:ident role_args { a=PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, PVIP_node_new_children1(&(G->data), PVIP_NODE_DOES, a)); } (
        - ( 'is' | 'hides' ) ws+ b:is_item { PVIP_node_push_child(a, b); }
        | - 'does' ws+ b:ident role_args { PVIP_node_push_child(a, PVIP_node_new_children1(&(G->data), PVIP_NODE_DOES, b)); }
    )* { $$=a; }
role_args = ( '[' - expr - ']' )?

# class Foo is Base / is repr('CStruct') / is export / is rw: a parent class (IS), else a PAIR(trait, argument)
is_item =
    'repr' - '(' - s:string - ')' {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "repr", 4), s);
    }
    | < ( 'export' | 'rw' | 'hidden' ) > ![-a-zA-Z0-9_] ( - '(' ( !')' . )* ')' )? {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng), NOP());
    }
    | a:ident '(' - ( expr - )? ')' { PVIP_node_change_type(a, PVIP_NODE_STRING); $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, a, NOP()); }
    | a:ident ( '[' - expr - ']' )? { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_IS, a); }

# .^name: the meta method of the topic
it_method = '.&' ( i:ident | b:block { i = PVIP_node_new_children1(&(G->data), PVIP_NODE_LAMBDA, b); } ) { a=NULL; } ( a:paren_args )? {
        $$ = p6_ampcall(&(G->data), p6_topicvar(&(G->data)), i, a); }
    | '.=' - i:ident { a=NULL; } ( a:paren_args )? {
        $$ = p6_dotassign(&(G->data), PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "$_", 2),
                          a ? PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, i, a) : i); }
    | '.++' { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_POSTINC, p6_topicvar(&(G->data))); }
    | '.--' { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_POSTDEC, p6_topicvar(&(G->data))); }
    | '.?' i:ident { a=NULL; } a:paren_args? { $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_SAFE_METHODCALL, p6_topicvar(&(G->data)), i, MAYBE(a)); }
    | '.' &["'] i:string a:paren_args { $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_METHODCALL, p6_topicvar(&(G->data)), i, a); }
    | '.' &'$' i:scalar { a=NULL; } a:paren_args? { $$ = p6_ampcall(&(G->data), p6_topicvar(&(G->data)), i, a); }
    # .[0], .<k>, .{k}, .(args): of the topic
    | '.' '[' - i:expr - ']' { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_ATPOS, p6_topicvar(&(G->data)), i); }
    | '.' '<' - i:atkey_key - '>' { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_ATKEY, p6_topicvar(&(G->data)), i); }
    | '.' '{' - i:expr - '}' { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_ATKEY, p6_topicvar(&(G->data)), i); }
    | '.' a:paren_args { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, p6_topicvar(&(G->data)), a); }
    | '.^' i:ident {
        $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_META_METHOD_CALL, PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "$_", 2), i, NOP());
    }
    | (
        '.' i:ident { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_IT_METHODCALL, i); i=$$; }
        (
            a:paren_args { PVIP_node_push_child(i, a); }
            | ':' ![:] - a:bare_args { PVIP_node_push_child(i, a); }   # .grep: { ... }
        )?
    ) { $$=i; }

# sub infix:<+>(..) / prefix:<..> / postfix:<..>: an operator definition
subname = opname | ident
opname = k:opcat ':' ( '<<' - < ( !'>>' !( ' '+ '>>' ) . )+ > - '>>' | '«' - < ( !'»' !( ' '+ '»' ) . )+ > - '»' | 'sym'? '<' < ( !'>' . )+ > '>' | '[' - ['"] < [^'"]+ > ['"] - ']' ) {
        char ob[96]; int ol = snprintf(ob, sizeof ob, "%.*s:<%.*s>", (int)k->pv->len, k->pv->buf, yyleng, yytext);
        $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, ob, ol); }
opcat = < ( 'infix' | 'prefix' | 'postfix' | 'circumfix' | 'postcircumfix' | 'term' | 'trait_mod' | 'trait_auxiliary' ) > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, yytext, yyleng); }

# Int:D / Foo::Bar:U / Any:_: a type with a definedness smiley (p6_isa checks it)
ident =
    < [A-Z] [A-Za-z0-9_]* ( '::' [A-Za-z_] [A-Za-z0-9_]* )* ':' [DU_] ![-A-Za-z0-9_:<] > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, yytext, yyleng); }
    | ident0
ident0 =
    opname |
    < [a-zA-Z_] [a-zA-Z0-9_]* ':<' ( !'>' . )+ '>' > { p6_uni_warn(yytext, yyleng); $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, yytext, yyleng); }
    | < '::'? ( uni1 | '_' &[A-Za-z0-9_] ) ( [A-Za-z0-9_] | uniw | [-'] &( [A-Za-z_] | uniw ) )* ( '::' uni1 ( [A-Za-z0-9_] | uniw )* )* > { p6_uni_warn(yytext, yyleng); $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, yytext, yyleng); }
    | < uni1 ( [a-zA-Z0-9] | uniw )* ( [-_] ( [a-zA-Z0-9] | uniw )+ )* > {
        p6_uni_warn(yytext, yyleng);
        $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, yytext, yyleng);
    }


hash = '{' -
    ( p1:pair | !'|' p1:hash_spread ) { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_HASH, p1); p1=$$; } ( -  ',' - ( p2:pair | p2:hash_spread ) { PVIP_node_push_child(p1, p2); $$=p1; } )*
    ','?
    - '}' { $$=p1; }
    | '{' - '}' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_HASH); }
    | ':{' - p1:hash_item { p1 = PVIP_node_new_children1(&(G->data), PVIP_NODE_HASH, p1); $$=p1; } ( - ',' - p2:hash_item { PVIP_node_push_child(p1, p2); $$=p1; } )* ( - ',' )? - '}' { $$=p1; }
    | ':' &'{' h:hash { $$ = h; }   # :{ ... } object hash: a plain hash here (the keys are not kept as objects)

# { a => 1, %h }, { |%h }: the pairs of the hash
hash_spread = '|'? &'%' v:variable &( - ( ',' | '}' ) ) { $$ = v; }

hash_item = pair | k:term - '=>' - v:item_assignment_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, k, v); }

pair =
    # :42a is a => 42
    k:hash_key - '=>' - v:loose_unary_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, k, v); }
    | ':' < [0-9]+ [a-zA-Z_] [-a-zA-Z0-9_]* > {
        int d = 0;
        while (d < yyleng && yytext[d] >= '0' && yytext[d] <= '9') d++;
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext + d, yyleng - d),
                                     PVIP_node_new_intf(&(G->data), PVIP_NODE_INT, yytext, d, 10));
    }
    | ':' key:ident '\\' ws+ '<' value:ident '>' { PVIP_node_change_type(key, PVIP_NODE_STRING); PVIP_node_change_type(value, PVIP_NODE_STRING); $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, key, value); }
    | ':' < key:ident > '<' value:ident '>' {
        PVIP_node_change_type(key, PVIP_NODE_STRING);
        PVIP_node_change_type(value, PVIP_NODE_STRING);
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, key, value);
    }
    | ':' key:ident '«' < ( !'»' . )* > '»' {
        PVIP_node_change_type(key, PVIP_NODE_STRING);
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, key, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng)); }
    | ':' key:ident '(' - value:semi_lists - ')' { PVIP_node_change_type(key, PVIP_NODE_STRING); $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, key, value); }
    | ':' key:ident '{' - '}' { PVIP_node_change_type(key, PVIP_NODE_STRING); $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, key, PVIP_node_new_children(&(G->data), PVIP_NODE_HASH)); }
    | ':' key:ident &'{' b:block_core { PVIP_node_change_type(key, PVIP_NODE_STRING); $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, key, b->type == PVIP_NODE_HASH ? b : PVIP_node_new_children1(&(G->data), PVIP_NODE_LAMBDA, b)); }
    | ':' key:ident '(' - ')' { PVIP_node_change_type(key, PVIP_NODE_STRING); $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, key, PVIP_node_new_children(&(G->data), PVIP_NODE_LIST)); }
    # :sep<|>, :pkgver<1.0>: any one word is the string value
    | ':' key:ident '<' < [^ \t\n<>]+ > '>' {
        PVIP_node_change_type(key, PVIP_NODE_STRING);
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, key, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng));
    }
    | ':' < key:ident > '(' value:expr ')' {
        PVIP_node_change_type(key, PVIP_NODE_STRING);
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, key, value);
    }
    | ':' < key:ident > '[' - value:expr - ']' {
        PVIP_node_change_type(key, PVIP_NODE_STRING);
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, key, value);
    }
    | ':' < ( '_' | uni1 ) ( [a-zA-Z0-9_] | uniw | '-' ( '_' | uni1 ) )* > { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng), PVIP_node_new_children(&(G->data), PVIP_NODE_TRUE)); }
    | ':!' < ( '_' | uni1 ) ( [a-zA-Z0-9_] | uniw | '-' ( '_' | uni1 ) )* > { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng), PVIP_node_new_children(&(G->data), PVIP_NODE_FALSE)); }
# :$<foo> is foo => $<foo>; :$x is x => $x (the key without sigil and twigil; only a named variable has a pv)
    | ':$<' - k:atkey_key - '>' {
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, k->pv->buf, k->pv->len),
            PVIP_node_new_children2(&(G->data), PVIP_NODE_ATKEY, PVIP_node_new_children(&(G->data), PVIP_NODE_SPECIAL_VARIABLE_REGEXP_MATCH),
                                    PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, k->pv->buf, k->pv->len)));
    }
    | ':' v:variable {
        size_t kl = 0;
        const char *kb = p6_varkey(v, &kl);
        $$ = kb ? PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, kb, kl), v) : v;
    }

# a bareword key: `clé => 1`, `über-x => 2` (an identifier, also UTF-8, or digits)
hash_key =
    < ( [a-zA-Z0-9_] | uniw )+ ( '-' ( '_' | uni1 ) ( [a-zA-Z0-9_] | uniw )* )* > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
    | string

qw =
    '<<' - qw_list - '>>'
    | '<' - qw_list - '>'
    | '«' < ( !'»' . )* > '»' { $$ = p6_qwords(&(G->data), yytext, yyleng); }
    | '<' - '>' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_LIST); }

qw_list =
        a:qw_item { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, a); a = $$; }
        ( ws+ b:qw_item { PVIP_node_push_child(a, b); $$ = a; } )*
        { $$=a; }

# I want to use [^ ] but greg does not support it...
# https://github.com/nddrylliog/greg/issues/12
qw_item = < [^ >\n]+ > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }

# TODO optimize
funcdef =
    ( 'my' | 'our' ) ws+ ( 'proto' | 'only' ) ws+ f:funcdef { $$ = f; }
    | 'my' ws - f:funcdef { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_MY, NOP(), f); }
    # my Bool sub f(..): the return type in front
    | 'my' ws+ !'sub' ident ws+ &( 'sub' ws ) f:funcdef { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_MY, NOP(), f); }
    | 'our' ws - f:funcdef { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_OUR, f); }
    # sub MAIN($a, *@b);  a forward declaration: no code
    | 'sub' { p=NULL; } ws+ i:subname - '(' - p:params? - ( rettype - )? ')' - &';' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_NOP); }
    | 'sub' { p=NULL; rt=NULL; } ws+ i:subname - '(' - p:params? - ( rt:rettype - )? ')' - ( rt:returns_type - )? tr:sub_traits - b:body {
        $$ = p6_func(&(G->data), i, p, rt, tr, b);
    }
    | 'macro' { p=NULL; } ws+ i:ident - '(' - p:params? - ')' - b:block {
        $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_MACRO, i, p ? p : PVIP_node_new_children(&(G->data), PVIP_NODE_PARAMS), b);
    }
    | 'macro' ws+ i:ident - b:block {
        $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_MACRO, i, PVIP_node_new_children(&(G->data), PVIP_NODE_PARAMS), b);
    }
    | 'sub' { rt=NULL; } ws+ i:ident - ( rt:returns_type - )? tr:sub_traits - b:body {
        PVIPNode* pp = PVIP_node_new_children(&(G->data), PVIP_NODE_PARAMS);
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_FUNC, i, pp, p6_trait_export(&(G->data), tr), b);
        PVIP_node_push_child($$, MAYBE(rt));
        PVIP_node_push_child($$, tr);
    }
    | 'multi' ws+ f:funcdef {
        $$ = CHILDREN1(PVIP_NODE_MULTI, f);
    }
    | 'multi' ws+ f:funcdef_nosub {
        $$ = CHILDREN1(PVIP_NODE_MULTI, f);
    }

# `proto foo(|) {*}` / `multi foo($x) { }`: the sub without `sub` (only after proto and multi)
funcdef_nosub = !( ( 'sub' | 'method' | 'submethod' | 'token' | 'rule' | 'regex' ) ![-a-zA-Z0-9_] ) { p=NULL; rt=NULL; }
    i:subname - '(' - p:params? - ( rt:rettype - )? ')' - ( rt:returns_type - )? tr:sub_traits - b:body {
        $$ = p6_func(&(G->data), i, p, rt, tr, b);
    }

# `--> Bool` / `--> int32` and `returns Int`: the type node (an IDENT). Only native subs use it
# (the conversion of the result), there is no runtime type check.
rettype = '-->' - ( t:ptype - ( 'of' ws+ ptype - )* ( '(' - ')' - )? | t:rettype_lit ) { $$ = t; }
rettype_lit = integer | dec_number | string | array | '-' n:integer { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_UNARY_MINUS, n); } | variable
returns_type = ( 'returns' | 'of' ) ws+ t:ptype { $$ = t; }

# a type name with an optional parameterization: Int, Int:D, Foo::Bar, CArray[int32], Pointer[CArray[num64]]
ptype = ( i:ident | '::?' ( 'CLASS' | 'ROLE' ) ( ':' [UD_] )? { i = PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "Any", 3); } ) ( < '(' [A-Za-z0-9_:]* ( '(' [A-Za-z0-9_:]* ')' )? ')' > { PVIP_string_concat(i->pv, yytext, yyleng); } )? ( < '[' - ptype_in ( - ',' - ptype_in )* - ']' > { PVIP_string_concat(i->pv, yytext, yyleng); } )? { $$ = i; }
ptype_in = [A-Za-z_] [A-Za-z0-9_]* ( '::' [A-Za-z_] [A-Za-z0-9_]* )* ( '[' - ptype_in ( - ',' - ptype_in )* - ']' )? | [0-9]+

# the traits of a sub: is export(:tag), is native('lib', v6), is symbol('c_name'), is test-assertion, ..
# A LIST of PAIR(name, the argument expression or NOP).
sub_traits = { a=NULL; } ( - a:sub_trait { a = PVIP_node_new_children1(&(G->data), PVIP_NODE_LIST, a); }
                             ( - b:sub_trait { PVIP_node_push_child(a, b); } )* )?
    { $$ = a ? a : PVIP_node_new_children(&(G->data), PVIP_NODE_LIST); }
sub_trait = ( 'is' | 'will' | 'hides' ) ws+ n:trait_name { a=NULL; } ( '(' - a:expr? - ')' | a:qw )? {
    $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_PAIR, n, MAYBE(a));
}
trait_name = < [a-zA-Z_] [-a-zA-Z0-9_:.]* > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }

lambda =
    {p=NULL; } '->' - ( !'{' !'-->' p:params )? - rettype? b:body {
        if (!p) {
            p = PVIP_node_new_children(&(G->data), PVIP_NODE_PARAMS);
        }
        $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LAMBDA, p, b);
    }
    | '<->' - p:params - b:body { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_LAMBDA, p, b); $$->line_number |= PVIP_IS_RW; }   # <-> $x: the parameters are rw
    | b:block_core { p6_tailwhen(&(G->data), b); $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_LAMBDA, b); }
    | &( 'sub' ws+ ident ) f:funcdef { $$ = f; }
    | {p=NULL; } ( 'sub' | 'method' ) ![-a-zA-Z0-9_] - &[({] ( '(' - p:params? - ( rettype - )? ')' )? - sub_traits - b:body {
        if (!p) p = PVIP_node_new_children(&(G->data), PVIP_NODE_PARAMS);
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_FUNC, PVIP_node_new_children(&(G->data), PVIP_NODE_NOP), p, NOP(), b); }
    | {p=NULL; } 'sub' ![-a-zA-Z0-9] - ( '(' - p:params? - ( rettype - )? ')' | !'{' !( 'is' ws ) p:params )? - sub_traits - b:body {
        if (!p) {
            p = PVIP_node_new_children(&(G->data), PVIP_NODE_PARAMS);
        }
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_FUNC, PVIP_node_new_children(&(G->data), PVIP_NODE_NOP), p, NOP(), b);
    }

# a method signature may start with an invocant: `$s:`, `Foo $s:`, or only its type `Foo:D:`
params =
    ( '::?' [A-Z]+ | ident ) ( ':' [UD_] )? ':' ![:] ( - &( ')' | '-->' ) { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_PARAMS); } | ws+ v:params { $$ = v; } )
    | ';;' - v:params { $$ = v; }
    | v:param { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_PARAMS, v); v=$$; }
    ( - ':' ![:] { v->children.nodes[0]->children.nodes[3]->iv |= PVIP_FUNC_ATTR_INVOCANT; } ( - v1:param { PVIP_node_push_child(v, v1); $$=v; } )? )?
    ( - ( ',' | ';;' ) - v1:param { PVIP_node_push_child(v, v1); $$=v; } )* ( - ',' )?
    { $$=v; }

# Str $x=""
param =
    { i=NULL; is_copy=NULL; is_rw=NULL; is_ref=NULL; }
    # sub f(int32, Str is encoded('utf8')): a type without a name
    i:ptype ( ':' [UDT] ![a-zA-Z0-9_] )? &( - ( ',' | ')' | '-->' | 'is' ws ) )
    ( - 'is' ws+ ( is_copy:is_copy | is_rw:is_rw | is_ref:is_ref | param_trait ) )* {
        int attr = 0;
        if (is_copy) attr |= PVIP_FUNC_ATTR_IS_COPY;
        if (is_rw) attr |= PVIP_FUNC_ATTR_IS_RW;
        if (is_ref) attr |= PVIP_FUNC_ATTR_IS_REF;
        $$ = CHILDREN4(PVIP_NODE_PARAM, i, p6_anon_param(&(G->data), '$'), NOP(), PVIP_node_new_int(&(G->data), PVIP_NODE_INT, attr));
    }
    | { i=NULL; d=NULL; is_copy=NULL; is_rw=NULL; is_ref=NULL; wh=NULL; rq=NULL; op=NULL; sg=NULL; }
    (
        ( i:ptype ( ':' [UDT] ![a-zA-Z0-9_] )? ws+ )? # type, with an optional smiley :U :D :T
        ( ':' < [A-Za-z_] [-A-Za-z0-9_]* > '(' &( - [(\[] ) { v = CHILDREN2(PVIP_NODE_PAIR, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng), p6_anon_param(&(G->data), '$')); }
            - sg:subsig - ')'
        | sg:subsig { v = p6_anon_param(&(G->data), '$'); }
        | v:param_term ( - sg:subsig_a )? )
        ( - ':'? '(' { cs=NULL; crt=NULL; } - cs:params? - ( crt:rettype - )? ')' {
            if (v->type == PVIP_NODE_VARIABLE && v->pv && v->pv->buf[0] == '&') i = p6_cb_type(&(G->data), cs, crt);
            else if (cs) sg = cs; } )?
        ( rq:param_required | op:param_optional )?
        (
            - (
                d:param_defaults | 'where' ws+ wh:item_assignment_expr | (
                    'is' ws+  (
                       is_copy:is_copy
                       | is_rw:is_rw
                       | is_ref:is_ref
                       | param_trait
                    )
                )
            )
        )*
    ) {
        int attr = 0;
        if (is_copy) {
            attr |= PVIP_FUNC_ATTR_IS_COPY;
        }
        if (is_rw) {
            attr |= PVIP_FUNC_ATTR_IS_RW;
        }
        if (is_ref) {
            attr |= PVIP_FUNC_ATTR_IS_REF;
        }
        if (rq) attr |= PVIP_FUNC_ATTR_REQUIRED;
        if (op) attr |= PVIP_FUNC_ATTR_OPTIONAL;
        $$ = CHILDREN4(PVIP_NODE_PARAM, MAYBE(i), v, MAYBE(d), PVIP_node_new_int(&(G->data), PVIP_NODE_INT, attr));
        if (wh) PVIP_node_push_child($$, PVIP_node_new_children1(&(G->data), PVIP_NODE_WHERE, wh)); /* 5th child: where EXPR */
        $$ = p6_param_ss(&(G->data), $$, sg);
    }

subsig = '(' - p:params - ( rettype - )? ')' { $$ = p; } | subsig_a
subsig_a = '[' - p:params - ']' { $$ = p; }

param_required = '!' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_NOP); }
param_optional = '?' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_NOP); } # $x? : optional, undef when missing
param_term =
    # the second child is the kind of a slurpy array: 2 `**@a` (the arguments as they are), 3 `+@a` (one list argument is
    # the list), 4 `|c` (as 2, the variable is the sigilless `c`); a plain `*@a` flattens
    '**' v:array_var { $$ = CHILDREN2(PVIP_NODE_VARGS, v, PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 2)); }
    | '+' v:array_var { $$ = CHILDREN2(PVIP_NODE_VARGS, v, PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 3)); }
    | '*' v:array_var { $$ = CHILDREN1(PVIP_NODE_VARGS, v); }
    | '*' < [@%] > &( - [,;)\]{(] | [!.] [a-z] ) { $$ = CHILDREN1(PVIP_NODE_VARGS, p6_anon_param(&(G->data), yytext[0])); }
    | '*' v:hash_var { $$ = CHILDREN1(PVIP_NODE_VARGS, v); } # *%rest: the named arguments nobody else took
    | '\\' < varname > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, yytext, yyleng); } # sigilless: sub f(\x) { x + 1 }
    | '|' < [a-zA-Z_] ( [a-zA-Z0-9_] | '-' [a-zA-Z_] )* > { /* |c: the sigilless capture `c`, the list of the arguments (kind 4) */
        $$ = CHILDREN2(PVIP_NODE_VARGS, PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, yytext, yyleng), PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 4)); }
    | '|' &(- ( [,;)\]{(] | 'where' ws | 'is' ws | '-->' )) { $$ = CHILDREN2(PVIP_NODE_VARGS, PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "@__capture", 10), PVIP_node_new_int(&(G->data), PVIP_NODE_INT, 2)); }
    | '*' v:scalar { $$ = v; }
    | ':' < [$@%] > &( - [,)] ) { $$ = CHILDREN2(PVIP_NODE_PAIR, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "", 0), p6_anon_param(&(G->data), yytext[0])); }
    | < [$@%] > &( [?!] | - ( [,;)=\]] | '-->' | 'where' ws | 'is' ws ) | - [{] | - [(\[] ) { $$ = p6_anon_param(&(G->data), yytext[0]); } # sub f($, @): no name
    | term
is_copy = 'copy' ![-a-zA-Z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_IS_COPY); }
is_rw = 'rw' ![-a-zA-Z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_IS_RW); }
is_ref = 'ref' ![-a-zA-Z0-9_] { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_IS_REF); }
# is encoded('utf8'), is raw, is readonly, ..: accepted and ignored
param_trait = [a-z] [-a-zA-Z0-9_]* ( '(' ( !')' . )* ')' )?

body = b:block_core { $$ = p6_body(&(G->data), b); }

param_defaults =
    '=' - e:item_assignment_expr { $$=e; }

block = b:block_core !'.' { $$ = b; }
block_core =
    { ENTER; s=NULL; } ('{' - s:statementlist? - '}') {
        if (!s) {
            /* empty block */
            $$=PVIP_node_new_children(&(G->data), PVIP_NODE_BLOCK);
        } else if (s->children.nodes[0]->type == PVIP_NODE_PAIR && !p6_node_topic(s->children.nodes[0])) {
            PVIP_node_change_type(s, PVIP_NODE_HASH);
            $$=s;
        } else if (s->children.nodes[0]->type == PVIP_NODE_LIST && s->children.nodes[0]->children.size > 0 && node_all_children_are(s->children.nodes[0], PVIP_NODE_PAIR) && !p6_node_topic(s->children.nodes[0])) {
            PVIP_node_change_type(s, PVIP_NODE_HASH);
            $$=s;
        } else {
            $$=PVIP_node_new_children1(&(G->data), PVIP_NODE_BLOCK, s);
        }
        LEAVE;
    }

# XXX optimizable
array =
    '[' a:reduce_operator ']' ( '(' - ')' )? &( - ( [;)}] | !. ) | ',' ) { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_REDUCE, a, PVIP_node_new_children(&(G->data), PVIP_NODE_LIST)); } # [+]()
    | '[' a:reduce_operator ']' '(' - b:semi_lists - ')' { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_REDUCE, a, b); } # [Z](1, 2; 3, 4)
    | '[' a:reduce_operator ']' '(' - b:expr - ')' { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_REDUCE, a, b); } # [+](1, 2), 3: a call
    | '[' a:reduce_operator ']' - b:list_infix_expr { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_REDUCE, a, b); } # say [+] 1,2,3
    | '[' - e:expr - ']' {
        if (PVIP_node_category(e->type) == PVIP_CATEGORY_CHILDREN && e->type == PVIP_NODE_LIST) {
            PVIP_node_change_type(e, PVIP_NODE_ARRAY);
            $$=e;
        } else {
            $$=PVIP_node_new_children1(&(G->data), PVIP_NODE_ARRAY, e);
        }
    }
    | '[' - ']' { $$ = PVIP_node_new_children(&(G->data), PVIP_NODE_ARRAY); }

variable = scalar | array_var | hash_var | twvars | funcref | attr_vars

array_var = < '@' varname ( '::' varname )* > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, yytext, yyleng); }
    | '@' s:scalar { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_ARRAY_DEREF, s); }

hash_var = < '%' !'%' varname ( '::' varname )* > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, yytext, yyleng); }

scalar =
    '$' s:scalar { $$ = PVIP_node_new_children1(&(G->data), PVIP_NODE_SCALAR_DEREF, s); }
    | < '$' varname ( '::' varname )* > { assert(yyleng > 0); p6_uni_warn(yytext + 1, yyleng - 1); $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, yytext, yyleng); }
    | < '$' [0-9]+ > ![a-zA-Z_] { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, yytext, yyleng); } # $0, $1: match groups
    | '$!' ![a-zA-Z0-9_] { $$=PVIP_node_new_children(&(G->data), PVIP_NODE_SPECIAL_VARIABLE_EXCEPTIONS); }
    | '$<' - k:atkey_key - '>' { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_ATKEY, PVIP_node_new_children(&(G->data), PVIP_NODE_SPECIAL_VARIABLE_REGEXP_MATCH), k); }
    | '$/' { $$=PVIP_node_new_children(&(G->data), PVIP_NODE_SPECIAL_VARIABLE_REGEXP_MATCH); }

decl_var = array_var | hash_var | scalar | dyn_var

# $*OUT as the target of a declaration or assignment: the variable, not the node of its value
dyn_var = < [$@%] '*' varname > { p6_dyn_note(yytext, yyleng); $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, yytext, yyleng); }

uni1 = [A-Za-z] | ( [\300-\337] [\200-\277] | [\340-\357] [\200-\277] [\200-\277] | [\360-\364] [\200-\277] [\200-\277] [\200-\277] ) &{ yy_uni(G, 1) }
uniw = ( [\300-\337] [\200-\277] | [\340-\357] [\200-\277] [\200-\277] | [\360-\364] [\200-\277] [\200-\277] [\200-\277] ) &{ yy_uni(G, 0) }
varname = ( [a-zA-Z_] | uniw ) ( [a-zA-Z0-9_]+ | uniw | [-'] ( [a-zA-Z_] | uniw ) ( [a-zA-Z0-9_] | uniw )* )*

#  <?MARKED('endstmt')>
#  <?terminator>
eat_terminator =
    (';' -) | end-of-file

dec_number =
    <[0-9] [0-9_]* ( '.' [0-9_]+ )? [eE] [-+]? [0-9]+> {
    $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, p6_no_(yytext), yyleng);
}
    | <([.][0-9]+ ( [eE] [-+]? [0-9]+ )?)> {
    $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, yytext, yyleng);
}
    | <([0-9] [0-9_]* '.' [0-9] [0-9_]*)> {
    $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, p6_no_(yytext), yyleng);
}
    | <([0-9_]+)> {
    $$ = PVIP_node_new_intf(&(G->data), PVIP_NODE_INT, yytext, yyleng, 10);
}

vulgar = '⅓' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.33333333333333333", 19); }
    | '⅔' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.66666666666666667", 19); }
    | '⅕' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.2", 3); }
    | '⅖' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.4", 3); }
    | '⅗' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.6", 3); }
    | '⅘' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.8", 3); }
    | '⅙' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.16666666666666667", 19); }
    | '⅚' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.83333333333333333", 19); }
    | '⅛' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.125", 5); }
    | '⅜' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.375", 5); }
    | '⅝' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.625", 5); }
    | '⅞' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.875", 5); }
    | '⅐' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.14285714285714285", 19); }
    | '⅑' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.11111111111111111", 19); }
    | '⅒' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.1", 3); }
    | '½' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.5", 3); }
    | '¼' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.25", 4); }
    | '¾' { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_NUMBER, "0.75", 4); }

complex =
    < (
        [0-9_]+ ('.' [0-9_]+)?
        | ('.' [0-9]+)
    ) ( [eE] [-+]? [0-9]+ )? > 'i' ![-a-zA-Z0-9_] { $$ = PVIP_node_new_number(&(G->data), PVIP_NODE_COMPLEX, yytext, yyleng); }

integer =
    '0b' <[01_]+> {
    $$ = PVIP_node_new_intf(&(G->data), PVIP_NODE_INT, yytext, yyleng, 2);
}
    | '0d' <[0-9]+> {
    $$ = PVIP_node_new_intf(&(G->data), PVIP_NODE_INT, yytext, yyleng, 10);
}
    | '0x' <[0-9a-fA-F_]+> {
    $$ = PVIP_node_new_intf(&(G->data), PVIP_NODE_INT, yytext, yyleng, 16);
}
    | '0o' <[0-7_]+> {
    $$ = PVIP_node_new_intf(&(G->data), PVIP_NODE_INT, yytext, yyleng, 8);
}
    | ':' i:integer_int '<' < [0-9a-zA-Z_.]+ ( ' '? '*' ' '? [0-9]+ ' '? '**' ' '? '-'? [0-9]+ ) > '>' {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_radix", 8), PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, i, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng))); }
    | ':' i:integer_int ( '«' < ( !'»' . )+ > '»' | '<<' < ( !'>>' . )+ > '>>' ) {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_radix", 8), PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, i, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng))); }
    | ':' < uniw > { i = PVIP_node_new_int(&(G->data), PVIP_NODE_INT, p6_ndigit(yytext, yyleng)); } '<' < [0-9a-zA-Z_.]+ > '>' {
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_radix", 8), PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, i, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng))); }
    | ':' i:integer_int '<' < [0-9a-zA-Z_.]+ > '>' ![-a-zA-Z0-9_] {
        if (memchr(yytext, '.', yyleng) || i->iv > 36 || p6_baddigit(yytext, yyleng, (int)i->iv))
            $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_radix", 8), PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, i, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng)));
        else $$ = PVIP_node_new_intf(&(G->data), PVIP_NODE_INT, yytext, yyleng, (int)i->iv);
    }
    | ':' i:integer_int '(' - v:expr - ')' { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_radix", 8), PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, i, v)); }
    | ':' i:integer_int &'[' v:array { $$ = PVIP_node_new_children2(&(G->data), PVIP_NODE_FUNCALL, PVIP_node_new_string(&(G->data), PVIP_NODE_IDENT, "p6_radix", 8), PVIP_node_new_children2(&(G->data), PVIP_NODE_ARGS, i, v)); }
    | ':10<' <[0-9]+> '>' {
        $$ = PVIP_node_new_intf(&(G->data), PVIP_NODE_INT, yytext, yyleng, 10);
    }
    | ':' i:integer_int '<' <[0-9a-fA-F]+> '>' {
        int base = i->iv;
        $$ = PVIP_node_new_intf(&(G->data), PVIP_NODE_INT, yytext, yyleng, base);
    }

integer_int =
    <[0-9]+> { $$ = PVIP_node_new_intf(&(G->data), PVIP_NODE_INT, yytext, yyleng, 10); }

string = dq_string | sq_string | cq_string | tq_string | qform
# the typographic quotes
tq_string = ( '‘' | '‚' | '’' ) < ( cm_brace | !'’' !'‘' . )* > ( '’' | '‘' ) { $$ = p6_qstr(&(G->data), yytext, yyleng, 1); }
    | ( '“' | '”' | '„' ) < ( cm_brace | !'”' !'“' . )* > ( '”' | '“' ) { $$ = p6_qstr(&(G->data), yytext, yyleng, 2); }

# ｢...｣ (Q): a literal string, no escapes and no interpolation; nested ｢｣ pairs are part of it
cq_string = '｢' < cq_body > '｣' { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
cq_body = ( '｢' cq_body '｣' | !'｣' . )*

dq_string =
    (
        '"' {
            G->data.literal_str = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "", 0);
        } (
            dq_string_inner
            | '>' { APPEND_S(">", 1); }
        )* '"' { $$=G->data.literal_str; }
    )
    | (
        'qq<' {
            G->data.literal_str = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "", 0);
        } (
            dq_string_inner
            | '"' { APPEND_S("\"", 1); }
        )* '>' { $$=G->data.literal_str; }
    )
    | (
        # qq/../, qq[..], qq(..), qq{..}, qq|..|, qq!..!, qq'..': the close delimiter is on a parse time stack
        'qq' < [/[(|!'{] > &{ p6_qq_push(G, yytext[0]) } {
            G->data.literal_str = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "", 0);
        } ( !qq_close qq_piece )* qq_close &{ p6_qq_pop() } { $$=G->data.literal_str; }
    )
    | &{ p6_qq_drop(G) }

qq_piece =
    < ( !qq_close !qq_nest [^>"{\\\n$%@&] )+ > { APPEND_S(yytext, yyleng); }
    | esc < . > &{ p6_qq_isclose(yytext[0]) || p6_qq_isnestc(yytext[0]) } { APPEND_S(yytext, yyleng); }
    # qq[a [b] c]: a balanced inner pair of the bracket delimiter is text
    | < qq_nest > { APPEND_S(yytext, yyleng); } ( !qq_close qq_piece )* < qq_close > { APPEND_S(yytext, yyleng); }
    | dq_string_inner
    | '"' { APPEND_S("\"", 1); }
    | '>' { APPEND_S(">", 1); }

# no < > capture inside these two: it would replace the yytext of the text run that tests them
qq_close = &. &{ p6_qq_isclose(G->buf[G->pos]) } .
qq_nest = &. &{ p6_qq_isnestc(G->buf[G->pos]) } .

dq_string_inner =
    (
        "\n" { G->data.line_number++; APPEND_S("\n", 1); }
        | "{" { p6_lit_push(G->data.literal_str); } - e:statementlist - "}" { G->data.literal_str = p6_lit_pop(); APPEND_N(e); }
        | "{" - "}" { APPEND_S("", 0); }
        | < [^>"{\\\n$%@&]+ > { APPEND_S(yytext, yyleng); }
        # "@a[0]", "@a[1,2]", "@a[]", "@a.join(',')", "$o.uc()": an array element/slice or a method call with parens
        | &'@' h:variable '[' - k:expr - ']' { APPEND_N(CHILDREN2(PVIP_NODE_ATPOS, h, k)); }
        | &'@' h:variable '[' - ']' { APPEND_N(CHILDREN1(PVIP_NODE_STRINGIFY, h)); }
        | &'@' h:variable '.' m:ident a:paren_args { APPEND_N(CHILDREN3(PVIP_NODE_METHODCALL, h, m, a)); }
        | &'$' h:variable '.' m:ident a:paren_args { APPEND_N(CHILDREN3(PVIP_NODE_METHODCALL, h, m, a)); }
        # "$(EXPR)", "@(EXPR)"
        | [$@] '(' { p6_lit_push(G->data.literal_str); } - ( k:mod_for | k:expr ) - ')' { G->data.literal_str = p6_lit_pop(); APPEND_N(CHILDREN1(PVIP_NODE_STRINGIFY, k)); }
        | [$@] '(' { p6_lit_push(G->data.literal_str); } - s:statement - e:statementlist - ')' { G->data.literal_str = p6_lit_pop();
            APPEND_N(CHILDREN1(PVIP_NODE_STRINGIFY, PVIP_node_new_children1(&(G->data), PVIP_NODE_DO_EXPR, PVIP_node_new_children1(&(G->data), PVIP_NODE_BLOCK, PVIP_node_new_children2(&(G->data), PVIP_NODE_STATEMENTS, s, e))))); }
        | '@' { APPEND_S("@", 1); }
        | h:variable '<' - k:atkey_key - '>' { APPEND_N((CHILDREN2(PVIP_NODE_ATKEY, h, k))); }
        # %hash{do_a}
        | h:variable '{' { p6_lit_push(G->data.literal_str); } - k:expr - '}' { G->data.literal_str = p6_lit_pop(); APPEND_N(CHILDREN2(PVIP_NODE_ATKEY, h, k)); }
        | h:variable ( '{' - '}' | '<' - '>' ) {  APPEND_N(CHILDREN1(PVIP_NODE_STRINGIFY, h)); }
        | &'&' h:funcref a:paren_args { APPEND_N(CHILDREN2(PVIP_NODE_FUNCALL, h, a)); }
        | '&' { APPEND_S("&", 1); }
        | '%' { APPEND_S("%", 1); }
        | v:variable { APPEND_N(v); }
        | esc 'a' { APPEND_S("\a", 1); }
        | esc 'b' { APPEND_S("\b", 1); }
        | esc 't' { APPEND_S("\t", 1); }
        | esc 'r' { APPEND_S("\r", 1); }
        | esc 'n' { APPEND_S("\n", 1); }
        | esc '"' { APPEND_S("\"", 1); }
        | esc '$' { APPEND_S("$", 1); }
        | esc '0' { APPEND_S("\0", 1); }
        | esc '{' { APPEND_S("{", 1); /* } */ }
        | esc 'c[' < [^\]]+ > ']' { APPEND_N(PVIP_node_new_string(&(G->data), PVIP_NODE_UNICODE_CHAR, yytext, yyleng)); }
        | esc 'c' < [@A-Z_a-z?] > { char cc = yytext[0] == '?' ? 127 : (char)(yytext[0] & 31); APPEND_S(&cc, 1); }   # \c@, \cA
        # \c10
        | esc 'c' < [0-9] [0-9] > {
            APPEND_DEC(yytext, yyleng);
        }
        # \x41, \x263A, \x[41], \x[41,42]: characters by code point
        | esc 'x' '[' - < [a-fA-F0-9]+ > - { APPEND_HEX(yytext, yyleng); } ( ',' - < [a-fA-F0-9]+ > - { APPEND_HEX(yytext, yyleng); } )* ']'
        | esc 'x' < [a-fA-F0-9]+ > { APPEND_HEX(yytext, yyleng); }
        | esc 'o' < [0-7]+ > { APPEND_OCT(yytext, yyleng); }
        | esc 'e' { APPEND_S("\033", 1); }
        | esc 'f' { APPEND_S("\f", 1); }
        | esc 'o[' - < [0-7]+ > - { APPEND_OCT(yytext, yyleng); } ( ',' - < [0-7]+ > - { APPEND_OCT(yytext, yyleng); } )* ']'
        | esc esc { APPEND_S("\\", 1) }
        # "\(" "\@" "\>" ...: an escaped non-word character is itself
        | esc < [^a-zA-Z0-9_\t\n] > { APPEND_S(yytext, yyleng); }
    )

# s/../../, s:g:i/../../, s{..} = expr, ss/../../ (sigspace), S/../../ (the new string), tr/../../, TR/../../: the
# flags child is the adverb text (":g :i "), with :__S / :__tr / :__TR for the forms (syn/pvip_to_pn.c p6_subst)
subst_lit =
    's' a:subst_advs '/' sp:subst_part '/' sr:subst_part '/' fl:subst_flags {
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_SUBST,
            PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "$_", 2), sp, sr, PVIP_node_append_string(&(G->data), a, fl->pv->buf, fl->pv->len));
    }
    | 's' a:subst_advs - < [{[] > &{ p6_rx_push(G, yytext[0]) } sp:rx_qbody qq_close &{ p6_qq_pop() } - '=' ![=>] - e:item_assignment_expr {
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_SUBST, PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "$_", 2), sp, e, a);
    }
    | &{ p6_qq_drop(G) }
    | 's' a:subst_advs - < [{[] > &{ p6_rx_push(G, yytext[0]) } sp:rx_qbody qq_close &{ p6_qq_pop() } - ( o:uinfix | o:metaop_base ) '=' ![=>] - e:item_assignment_expr { /* s[..] OP= EXPR */
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_SUBST, PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "$_", 2), sp,
               PVIP_node_new_children4(&(G->data), PVIP_NODE_METAOP, PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "I", 1), o, PVIP_node_new_children(&(G->data), PVIP_NODE_SPECIAL_VARIABLE_REGEXP_MATCH), e), a);
    }
    | &{ p6_qq_drop(G) }
    | sf:subst_kw ( &':' a:subst_advs < [,#] > | a:subst_advs < [!|%~@] > ) &{ p6_rx_push(G, yytext[0]) } sp:rx_qbody qq_close sr:rx_qbody qq_close &{ p6_qq_pop() } {
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_SUBST, PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "$_", 2), sp, sr, PVIP_node_append_string(&(G->data), a, sf->pv->buf, sf->pv->len)); }
    | &{ p6_qq_drop(G) }
    | fl:tr_kw - < [{[(] > &{ p6_rx_push(G, yytext[0]) } sp:rx_qbody qq_close &{ p6_qq_pop() } - < [{[(] > &{ p6_rx_push(G, yytext[0]) } sr:rx_qbody qq_close &{ p6_qq_pop() } {
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_SUBST, PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "$_", 2), sp, sr, fl); }
    | &{ p6_qq_drop(G) }
    | fl:tr_kw < [!|,#%~@] > &{ p6_rx_push(G, yytext[0]) } sp:rx_qbody qq_close sr:rx_qbody qq_close &{ p6_qq_pop() } {
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_SUBST, PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "$_", 2), sp, sr, fl); }
    | &{ p6_qq_drop(G) }
    | 'ss' a:subst_advs '/' sp:subst_part '/' sr:subst_part '/' {
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_SUBST,
            PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "$_", 2), sp, sr, PVIP_node_append_string(&(G->data), a, ":s ", 3));
    }
    | 'S' a:subst_advs '/' sp:subst_part '/' sr:subst_part '/' {
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_SUBST,
            PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "$_", 2), sp, sr, PVIP_node_append_string(&(G->data), a, ":__S ", 5));
    }
    | fl:tr_kw '/' sp:subst_part '/' sr:subst_part '/' {
        $$ = PVIP_node_new_children4(&(G->data), PVIP_NODE_SUBST, PVIP_node_new_string(&(G->data), PVIP_NODE_VARIABLE, "$_", 2), sp, sr, fl);
    }

tr_kw = < ( 'tr' | 'TR' ) > &( [/!|,#%~@[{] | ws* [[{] ) { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext[0] == 't' ? ":__tr " : ":__TR ", 6); }

subst_kw = 'ss' ![-a-zA-Z0-9_(] { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, ":s ", 3); }
    | 's' ![-a-zA-Z0-9_(] { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "", 0); }
    | 'S' ![-a-zA-Z0-9_(] { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, ":__S ", 5); }
subst_advs = a:subst_empty ( ':' < '!'? [a-zA-Z0-9]+ ( '(' [^)]* ')' )? > {
        a = PVIP_node_append_string(&(G->data), a, ":", 1); a = PVIP_node_append_string(&(G->data), a, yytext, yyleng);
        a = PVIP_node_append_string(&(G->data), a, " ", 1); } )* { $$ = a; }
subst_empty = '' { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "", 0); }

subst_part = < ( [^/\\] | '\\' . )* > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }

subst_flags = < [a-z]* > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }

perl5_regexp_start = ( 'm:P5/' | 'rx:P5/' ) { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_PERL5_REGEXP, "", 0); }

perl5_regexp =
    r:perl5_regexp_start (
        <[^/]+> { r=PVIP_node_append_string(&(G->data), r, yytext, yyleng); }
       | esc '/' { r=PVIP_node_append_string(&(G->data), r, "/", 1); }
    )+ '/' { $$=r; }

# m:i{..}, rx[..], m!..!, m :g/../: adverbs, then a delimiter (a bracket may follow whitespace); the body is taken
# as it is (balanced brackets and quoted text skipped) and translated by libp6
regexp_q =
    a:rx_kw ( ':' < '!'? [a-zA-Z0-9]+ ( '(' [^)]* ')' )? > {
        a = PVIP_node_append_string(&(G->data), a, ":", 1); a = PVIP_node_append_string(&(G->data), a, yytext, yyleng);
        a = PVIP_node_append_string(&(G->data), a, " ", 1); } )*
    ( - &[{[(] )? < [/{[(!|] > &{ p6_rx_push(G, yytext[0]) } b:rx_qbody qq_close &{ p6_qq_pop() } { $$ = p6_rx_node(&(G->data), a, b); }
    | &{ p6_qq_drop(G) }
    # regex { .. } / token { .. } / rule { .. }: an anonymous regex (rule: whitespace is significant)
    | k:grammar_rule_kind - '{' b:rx_body '}' {
        $$ = p6_rx_node(&(G->data), PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, k->pv->len == 4 && !memcmp(k->pv->buf, "rule", 4) ? ":s " : "", k->pv->len == 4 && !memcmp(k->pv->buf, "rule", 4) ? 3 : 0), b);
    }

rx_kw = 'ms' ![-a-zA-Z0-9_'] { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, ":s ", 3); }
    | ( 'rx' | 'm' ) ![-a-zA-Z0-9_'] { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "", 0); }

rx_qbody = < ( !qq_close rxq_unit )* > { int k; for (k = 0; k < yyleng; k++) if (yytext[k] == '\n') G->data.line_number++; $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
rxq_unit = esc . | "'" ( esc . | !"'" . )* "'" | '"' ( esc . | !'"' . )* '"' | '‘' ( !'’' . )* '’' | '“' ( !'”' . )* '”'
    | qq_nest ( !qq_close rxq_unit )* qq_close | .

# the body of `regex name { .. }`: balanced braces (code blocks), quoted text
rx_body = < rx_bpart* > { int k; for (k = 0; k < yyleng; k++) if (yytext[k] == '\n') G->data.line_number++; $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
rx_bpart = '{' rx_bpart* '}' | "'" ( esc . | !"'" . )* "'" | '"' ( esc . | !'"' . )* '"' | esc . | !'}' .

# my regex name { .. } / token / rule outside a grammar: a named regex for <name> in later regexes
regex_decl = ( ( 'my' | 'our' ) ws+ )? k:grammar_rule_kind ws+ n:grammar_rule_name - '{' b:rx_body '}' - ';'* {
        $$ = PVIP_node_new_children3(&(G->data), PVIP_NODE_GRAMMAR_RULE, k, n, b);
    }

regexp_start = ( 'm/' | 'rx/' | '/' ) { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_REGEXP, "", 0); }

regexp =
    r:regexp_start (
        < ( [^/{\\]+ | '{' rx_bpart* '}' | '{' | '\\' [^/] )+ > { r=PVIP_node_append_string(&(G->data), r, yytext, yyleng); }
       | esc '/' { r=PVIP_node_append_string(&(G->data), r, "/", 1); }
    )+ '/' { $$=r; }


esc = '\\'

sq_string = "'" { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, "", 0); } (
        "\n" { G->data.line_number++; $$=PVIP_node_append_string(&(G->data), $$, "\n", 1); }
        | < [^'\\\n]+ > { $$=PVIP_node_append_string(&(G->data), $$, yytext, yyleng); }
        | < "'" ( '\314' [\200-\277] | '\315' [\200-\257] ) > { $$=PVIP_node_append_string(&(G->data), $$, yytext, yyleng); }   # a quote with a combining mark is another character
        | esc "'" { $$=PVIP_node_append_string(&(G->data), $$, "'", 1); }
        | esc esc { $$=PVIP_node_append_string(&(G->data), $$, "\\", 1); }
        | < esc . > { $$=PVIP_node_append_string(&(G->data), $$, yytext, yyleng); }
    )* "'"

# q/../ Q[..] qw{..} qq:!a/../ q:c<..> Q:s|..|: any delimiter, brackets nest; the adverbs switch the interpolations
qform =
    k:qkind a:subst_advs '{{' < ( q_curly2 | &'}}}' '}' | !'}}' . )* > '}}' { $$ = p6_qform(&(G->data), k, a, yytext, yyleng, 0); }
    | k:qkind a:subst_advs '<<' < ( q_angle2 | !'>>' . )* > '>>' { $$ = p6_qform(&(G->data), k, a, yytext, yyleng, 0); }
    | k:qkind a:subst_advs '[[' < ( !']]' . )* > ']]' { $$ = p6_qform(&(G->data), k, a, yytext, yyleng, 0); }
    | k:qkind ( ws+ &':' )? a:subst_advs ( ws+ &[{[<|/!] )? !( '=' [>=~] ) < [^A-Za-z0-9_ \t\n\r(),;:.=>)}\]\\] > !( [\200-\377] ) &{ yytext[0] > 0 && p6_rx_push(G, yytext[0]) } b:qbody d:qclose &{ p6_qq_pop() } {
        $$ = p6_qform(&(G->data), k, a, b->pv->buf, b->pv->len, d->pv->buf[0]); }
    | &{ p6_qq_drop(G) } k:qkind
    | k:qkind a:subst_advs ws+ '((' < ( !'))' . )* > '))' { $$ = p6_qform(&(G->data), k, a, yytext, yyleng, 0); }
    | k:qkind a:subst_advs ws+ < '(' > &{ p6_rx_push(G, '(') } b:qbody d:qclose &{ p6_qq_pop() } { $$ = p6_qform(&(G->data), k, a, b->pv->buf, b->pv->len, 0); }
    | &{ p6_qq_drop(G) } k:qkind
    # q〝..〞, q♥..♥: any other opening bracket (its closing one ends the text) or symbol
    | k:qkind a:subst_advs ws* < [\342\343\357] [\200-\277] [\200-\277] > &{ p6_uq_open(yytext) } { o = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); } < ( esc . | &( . . . ) &{ !p6_uq_at(G) } . )* > &{ p6_uq_at(G) } . . . { $$ = p6_uqform(&(G->data), k, a, o, yytext, yyleng); }
    | &{0} o:ident
    | k:qkind a:subst_advs '««' < ( !'»»' . )* > '»»' { $$ = p6_qform(&(G->data), k, a, yytext, yyleng, 0); }
    | k:qkind a:subst_advs ws* '『' < ( !'』' . )* > '』' { $$ = p6_qform(&(G->data), k, a, yytext, yyleng, 0); }
    | k:qkind a:subst_advs ws* '“' < ( !'”' . )* > '”' { $$ = p6_qform(&(G->data), k, a, yytext, yyleng, 0); }
    | k:qkind a:subst_advs ws* '‘' < ( !'’' . )* > '’' { $$ = p6_qform(&(G->data), k, a, yytext, yyleng, 0); }
    | k:qkind a:subst_advs '«' < ( !'»' . )* > '»' { $$ = p6_qform(&(G->data), k, a, yytext, yyleng, 0); }
    | k:qkind a:subst_advs '「' < ( !'」' . )* > '」' { $$ = p6_qform(&(G->data), k, a, yytext, yyleng, 0); }
    | k:qkind a:subst_advs '｢' < ( !'｣' . )* > '｣' { $$ = p6_qform(&(G->data), k, a, yytext, yyleng, 0); }
q_angle2 = '<<' ( q_angle2 | !'>>' . )* '>>'
q_curly2 = '{{' ( q_curly2 | &'}}}' '}' | !'}}' . )* '}}'
qkind = < ( 'qq' | 'q' | 'Q' ) ( 'ww' | [sahfcbwx] )+ > &( [^-A-Za-z0-9_ \t\n\r(),;:.=>)}\]] | ':' [a-z!] ) { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }   # qa".." Qc{..} qqww<..>
    | < ( 'qqw' | 'qqx' | 'qq' | 'qw' | 'qx' | 'q' | 'Q' ) > ![-A-Za-z0-9_] { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
qbody = < ( !qq_close q_unit )* > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
qclose = < qq_close > { $$ = PVIP_node_new_string(&(G->data), PVIP_NODE_STRING, yytext, yyleng); }
q_unit = esc . | qq_nest ( !qq_close q_unit )* qq_close | .

comment =
    '#`[[' ( !']]' . )* ']]'
    | '#`[' ( cm_brack | !']' . )* ']'
    | '#`((' ( !'))' . )* '))'
    | '#`(' ( cm_paren | !')' . )* ')'
    | '#`（' ( !'）' . )* '）'
    | '#`{{' ( !'}}' . )* '}}'
    | '#`{' ( cm_brace | !'}' . )* '}'
    | '#`<' [^>]* '>'
    | '#`『' ( !'』' . )* '』' | '#`《' ( !'》' . )* '》' | '#`「' ( !'」' . )* '」' | '#`｢' ( !'｣' . )* '｣'
    | '#`«' ( !'»' . )* '»' | '#`“' ( !'”' . )* '”' | '#`‘' ( !'’' . )* '’' | '#`【' ( !'】' . )* '】'
    | '#`〈' ( !'〉' . )* '〉' | '#`᚛' ( !'᚜' . )* '᚜' | '#`⁅' ( !'⁆' . )* '⁆' | '#`﴾' ( !'﴿' . )* '﴿' | '#`❨' ( !'❩' . )* '❩'
    | '#' [^\n]* end-of-line

cm_brace = '{' ( cm_brace | !'}' . )* '}'
cm_brack = '[' ( cm_brack | !']' . )* ']'
cm_paren = '(' ( cm_paren | !')' . )* ')'

# white space
ws = 
    '\n' [ \t]* pod { NEWLINE; }
    | '\n=begin END\n' .* | ' ' | '\f' | '\v' | '\t' | '\205' | '\240'
    | '\n=END\n' .*
    | end-of-line
    | comment
    | '\\' &[ \t\n#]

pod =
    '=begin' [ \t]+ < [A-Za-z] [-A-Za-z0-9_:]* > &{ p6_pod_mark(yytext) } [^\n]* '\n' { NEWLINE; }
      ( !pod_end [^\n]* '\n' { NEWLINE; } )* pod_end [^\n]* ( &'\n' | !. )
    | '=finish' .*
    # =head1 .., =for .., =NAME ..: up to an empty line
    | '=' [a-z] [-a-zA-Z0-9]* ( [ \t] [^\n]* )? &'\n' ( '\n' ![ \t]*[\n=] [^\n]+ { NEWLINE; } )*
    | '=' [A-Z] [A-Z]+ [0-9]* ( [ \t] [^\n]* )? &'\n' ( '\n' ![ \t]*[\n=] [^\n]+ { NEWLINE; } )*
pod_end = [ \t]* '=end' [ \t]+ < [A-Za-z] [-A-Za-z0-9_:]* > &{ !strcmp(p6_pod_name, yytext) }

- = ws*

end-of-line = ( '\r\n' | '\n' | '\r' ) {
    G->data.line_number++;
}
end-of-file = !'\0'

%%

/* a name with non-ASCII characters: the TR39 checks (mixed scripts, confusables) only warn */
static void p6_uni_warn_at(const char *file, long line, const char *name, int len) {
  int i;
  for (i = 0; i < len; i++)
    if ((unsigned char)name[i] >= 0x80) {
      const char *msg = potion_uni_ident_check(name, len);
      if (msg) fprintf(stderr, "%s:%ld: Warning: %s: %.*s\n", file ? file : "-", line, msg, len, name);
      break;
    }
}
/* the UTF-8 character just matched ends at the input position: is it an XID_Start/XID_Continue
 * identifier character (core/unicode.c)? Looks back, never refills the input buffer. */
/* qq/../ and friends: the close delimiters of the open qq strings, a parse time stack (a nested qq
 * lives in a {closure}); each entry remembers where its qq started, so a qq that failed to parse
 * after the push is dropped by p6_qq_drop when the parser has backtracked before it */
static char p6_qq_close[32];
static int p6_qq_start[32], p6_qq_depth;
static int p6_qq_push(GREG *G, char open) {
  if (p6_qq_depth >= 32) return 0;
  p6_qq_close[p6_qq_depth] = open == '[' ? ']' : open == '(' ? ')' : open == '{' ? '}' : open == '<' ? '>' : open;
  p6_qq_start[p6_qq_depth++] = G->pos - 3; /* before the 'qq' and the delimiter */
  return 1;
}
/* m{..} / rx[..] / m!..!: the same stack as qq; the entry starts at the delimiter */
static int p6_rx_push(GREG *G, char open) {
  if (p6_qq_depth >= 32) return 0;
  p6_qq_close[p6_qq_depth] = open == '[' ? ']' : open == '(' ? ')' : open == '{' ? '}' : open == '<' ? '>' : open;
  p6_qq_start[p6_qq_depth++] = G->pos - 1;
  return 1;
}
/* a regex literal: the adverbs (":i :g ") in front of the body, which libp6 translates (lib/p6/p6regex.c);
 * :P5 / :Perl5 make it a perl regex, the body as it is */
static PVIPNode *p6_rx_node(PVIPParserContext *c, PVIPNode *adv, PVIPNode *body) {
  PVIPNode *r;
  const char *a = adv && adv->pv ? adv->pv->buf : "";
  size_t al = adv && adv->pv ? adv->pv->len : 0, k;
  for (k = 0; k + 3 <= al; k++)
    if (!memcmp(a + k, ":P5", 3) || (k + 6 <= al && !memcmp(a + k, ":Perl5", 6)))
      return PVIP_node_new_string(c, PVIP_NODE_PERL5_REGEXP, body->pv->buf, body->pv->len);
  r = PVIP_node_new_string(c, PVIP_NODE_REGEXP, a, al);
  return PVIP_node_append_string(c, r, body->pv->buf, body->pv->len);
}
static int p6_qq_isclose(char c) { return p6_qq_depth > 0 && p6_qq_close[p6_qq_depth - 1] == c; }
/* the open bracket of a qq[..] / qq(..) / qq{..} delimiter: a nested pair inside is text (in qq{..} not a closure) */
static int p6_qq_isnestc(char c) { char t = p6_qq_depth > 0 ? p6_qq_close[p6_qq_depth - 1] : 0; return (t == ']' && c == '[') || (t == ')' && c == '(') || (t == '}' && c == '{') || (t == '>' && c == '<'); }
static int p6_qq_pop(void) { if (p6_qq_depth > 0) p6_qq_depth--; return 1; }
/* a statement modifier on the next line: not after a line that ends with a closing brace (modsp) */
static int p6_not_after_brace(GREG *G) { return G->pos > 0 && G->buf[G->pos - 1] != 0x7d; }
static int p6_qq_drop(GREG *G) {
  while (p6_qq_depth > 0 && p6_qq_start[p6_qq_depth - 1] >= G->pos) p6_qq_depth--;
  return 0;
}

/* user operators are matched character by character (see p5_mop_*): mark / step / done */
static int p6_uop_start;
static int p6_uop_mark(GREG *G) { p6_uop_start = G->pos; return 1; }
static int p6_uop_step(GREG *G, int kind) {
  const char *t = G->buf + p6_uop_start;
  int n = G->pos - p6_uop_start + 1, i;
  for (i = 0; i < p6_uops_n; i++)
    if (p6_uops[i].kind == kind && (int)strlen(p6_uops[i].text) >= n && !strncmp(p6_uops[i].text, t, n)) return 1;
  return 0;
}
static int p6_uop_done(GREG *G, int kind) {
  const char *t = G->buf + p6_uop_start;
  int n = G->pos - p6_uop_start, i;
  for (i = 0; i < p6_uops_n; i++) {
    if (p6_uops[i].kind != kind || (int)strlen(p6_uops[i].text) != n || strncmp(p6_uops[i].text, t, n)) continue;
    if ((isalpha((unsigned char)p6_uops[i].text[0]) || p6_uops[i].text[0] == '_') && G->pos < G->limit &&
        (isalnum((unsigned char)G->buf[G->pos]) || G->buf[G->pos] == '_' || G->buf[G->pos] == '-')) continue;
    return 1;
  }
  return 0;
}
static int yy_uni(GREG *G, int first) {
  long q = G->pos, n;
  while (q > 0 && G->pos - q < 4 && ((unsigned char)G->buf[q - 1] & 0xC0) == 0x80) q--;
  if (q <= 0 || (unsigned char)G->buf[q - 1] < 0xC0) return 0;
  q--;
  n = G->pos - q;
  return potion_uni_ident_len(G->buf + q, n, first) == n;
}

/* sigilless parameters (sub f(\x) { x + 1 }): the names seen in `(\x)` / `, \y)` of the source; the parser
 * must not take `x + 1` for a call of a function x. A text scan, the parser has no symbol table at parse time. */
static char p6_sl_names[32][32];
static int p6_sl_n;
static void p6_sl_scan(const char *s, int len) {
  int i, j;
  for (i = 1; i + 1 < len; i++) {
    if (s[i] != '\\' || (s[i - 1] != '(' && s[i - 1] != ',' && s[i - 1] != ' ')) continue;
    if (!(isalpha((unsigned char)s[i + 1]) || s[i + 1] == '_')) continue;
    for (j = i + 1; j < len && (isalnum((unsigned char)s[j]) || s[j] == '_' || s[j] == '-'); j++) { }
    {
      int k = j;
      while (k < len && s[k] == ' ') k++;
      if (k < len && (s[k] == ')' || s[k] == ',' || s[k] == '=') && j - i - 1 < 32 && p6_sl_n < 32) {
        char nm[32];
        int d, dup = 0;
        memcpy(nm, s + i + 1, j - i - 1); nm[j - i - 1] = 0;
        for (d = 0; d < p6_sl_n; d++) if (!strcmp(p6_sl_names[d], nm)) dup = 1;
        if (!dup) strcpy(p6_sl_names[p6_sl_n++], nm);
      }
    }
  }
}
/* user operators: `sub infix:<plus>`, `multi sub prefix:<!!>`, ... the parser must know them while it parses */
/* $PRE::(E)POST: p6_indirect(PRE ~ "::" ~ E ~ POST, SIGIL) */
PVIPNode *p6_indirect_node(PVIPParserContext *d, PVIPNode *sigil, PVIPNode *pre, PVIPNode *e, PVIPNode *post) {
  PVIPNode *a = e;
  if (pre->pv->len) a = PVIP_node_new_children2(d, PVIP_NODE_STRING_CONCAT, PVIP_node_new_children2(d, PVIP_NODE_STRING_CONCAT, PVIP_node_new_string(d, PVIP_NODE_STRING, pre->pv->buf, pre->pv->len), PVIP_node_new_string(d, PVIP_NODE_STRING, "::", 2)), a);
  if (post->pv->len) a = PVIP_node_new_children2(d, PVIP_NODE_STRING_CONCAT, a, post);
  return PVIP_node_new_children2(d, PVIP_NODE_FUNCALL, PVIP_node_new_string(d, PVIP_NODE_IDENT, "p6_indirect", 11), PVIP_node_new_children2(d, PVIP_NODE_ARGS, a, sigil));
}
static void p6_uops_scan(const char *s, int len) {
  static const char *kinds[] = { "prefix:", "postfix:", "infix:" };
  static const int kv[] = { 0, 1, 2 };
  int i, k;
  for (i = 4; i < len; i++)
    for (k = 0; k < 3; k++) {
      int l = (int)strlen(kinds[k]);
      if (i + l + 2 < len && !strncmp(s + i, kinds[k], l) && s[i - 1] == ' ' && (!strncmp(s + i - 4, "sub ", 4) || (i > 5 && (!strncmp(s + i - 6, "multi ", 6) || !strncmp(s + i - 6, "proto ", 6))))) {
        int j, d, dup = 0, close, cl = !strncmp(s + i + l, "<<", 2) ? 2 : s[i + l] == '<' ? 1 : !strncmp(s + i + l, "\302\253", 2) ? 3 : 0, j0 = i + l + (cl > 1 ? 2 : 1);
        if (!cl) continue;
        while (j0 < len && s[j0] == ' ') j0++;
        for (j = j0; j < len && s[j] != '\n' && (cl == 1 ? s[j] != '>' : cl == 2 ? strncmp(s + j, ">>", 2) : strncmp(s + j, "\302\273", 2)); j++) ;
        close = j < len && s[j] != '\n';
        while (j > j0 && s[j - 1] == ' ') j--;
        /* Rakudo issue #2408: a user infix:<;> must not take the statement separator ';'
         * (the separator wins, the operator stays reachable only through other syntax);
         * learning it made the sub's own body `...; ...` a self-call (infinite recursion). */
        if (kv[k] == 2 && j - j0 == 1 && s[j0] == ';') continue;
        if (close && j - j0 > 0 && j - j0 < 32 && p6_uops_n < 32) {
          char nm[32];
          memcpy(nm, s + j0, j - j0); nm[j - j0] = 0;
          for (d = 0; d < p6_uops_n; d++) if (p6_uops[d].kind == kv[k] && !strcmp(p6_uops[d].text, nm)) dup = 1;
          if (!dup) { strcpy(p6_uops[p6_uops_n].text, nm); p6_uops[p6_uops_n++].kind = kv[k]; }
        }
      }
    }
}
/* the names of constants and of the literal keys of enums are terms: `NAME + 1` and `NAME < 3` are operators, no call
 * NAME(+1). A name that is also a sub of the program stays a listop. */
static char p6_tn_names[256][40];
static int p6_tn_n;
/* S is a constant, an enum key or a sigilless variable of the program (a term) */
int p6_is_term(const char *s, size_t n) {
  int i;
  for (i = 0; i < p6_tn_n; i++) if (strlen(p6_tn_names[i]) == n && !memcmp(p6_tn_names[i], s, n)) return 1;
  return 0;
}
static int p6_idch(char c) { return isalnum((unsigned char)c) || c == '_' || c == '-'; }
static void p6_tn_add(const char *src, int len, const char *s, int n) {
  static const char *kw[] = { "loop", "do", "state", "but", "my", "our", "until", "while", "unless", "if", "elsif", "else", "role",
    "class", "grammar", "token", "rule", "regex", "try", "has", "sub", "cmp", "enum", "END", "BEGIN", "so", "not", "andthen", "with",
    "without", "and", "orelse", "or", "xor", "for", "return", "say", "is", "ok", NULL }; /* reserved, except e and Z */
  char sub[48];
  int i, l;
  if (n < 1 || n >= 40 || p6_tn_n >= 256 || !(isalpha((unsigned char)s[0]) || s[0] == '_')) return;
  for (i = 0; kw[i]; i++) if ((int)strlen(kw[i]) == n && !memcmp(kw[i], s, n)) return;
  l = snprintf(sub, sizeof sub, "sub %.*s", n, s);
  for (i = 0; i + l < len; i++)
    if (src[i] == 's' && !memcmp(src + i, sub, l) && !p6_idch(src[i + l])) return;
  for (i = 0; i < p6_tn_n; i++) if ((int)strlen(p6_tn_names[i]) == n && !memcmp(p6_tn_names[i], s, n)) return;
  memcpy(p6_tn_names[p6_tn_n], s, n);
  p6_tn_names[p6_tn_n++][n] = 0;
}
static int p6_id_end(const char *s, int len, int i) { while (i < len && p6_idch(s[i])) i++; return i; }
/* the words and colon pairs of <a b :c<1>> from i on; the position after them */
static int p6_tn_words(const char *s, int len, int i) {
  while (i < len && s[i] != '>' && s[i] != '\xc2' && s[i] != ';') {
    int j;
    if (s[i] == ':') i++;
    j = p6_id_end(s, len, i);
    p6_tn_add(s, len, s + i, j - i);
    if (j < len && s[j] == '<') while (++j < len && s[j - 1] != '>') { }
    i = j == i ? i + 1 : j;
  }
  return i;
}
/* is the `\\` at I the one of a sigilless name, my \\x, (\\x, Int \\y), -> \\x ? */
static int p6_tn_bsl(const char *s, int i) {
  int j = i, k;
  while (j > 0 && s[j - 1] == ' ') j--;
  if (!j) return 0;
  if (s[j - 1] == '(' || s[j - 1] == ',') return 1;
  if (j == i) return 0;
  if (j > 1 && s[j - 1] == '>' && s[j - 2] == '-') return 1;
  for (k = j; k > 0 && (p6_idch(s[k - 1]) || s[k - 1] == ':'); k--) { }
  return k < j && (isupper((unsigned char)s[k]) || (j - k == 2 && !memcmp(s + k, "my", 2)) || (j - k == 3 && (!memcmp(s + k, "our", 3) || !memcmp(s + k, "int", 3)))
                   || (j - k == 5 && !memcmp(s + k, "state", 5)));
}
static int p6_has_word(const char *s, int len, const char *w) {
  int i, l = (int)strlen(w);
  for (i = 0; i + l < len; i++) if (!memcmp(s + i, w, l) && !p6_idch(s[i + l]) && (!i || !p6_idch(s[i - 1]))) return 1;
  return 0;
}
static void p6_tn_scan(const char *s, int len) {
  int i, j, k, depth;
  for (i = 0; i + 9 < len; i++) {
    if (s[i] == '\\' && (isalpha((unsigned char)s[i + 1]) || s[i + 1] == '_') && i && p6_tn_bsl(s, i)) {
      p6_tn_add(s, len, s + i + 1, p6_id_end(s, len, i + 1) - i - 1);
      continue;
    }
    if (i && (p6_idch(s[i - 1]) || s[i - 1] == '$' || s[i - 1] == '.' || s[i - 1] == ':')) continue;
    if (!memcmp(s + i, "constant ", 9)) { /* constant [Type] NAME = .. */
      j = i + 9;
      k = p6_id_end(s, len, j);
      if (k + 1 < len && s[k] == ' ' && isalpha((unsigned char)s[k + 1]) && memcmp(s + k, " is ", 4)) { j = k + 1; k = p6_id_end(s, len, j); }
      p6_tn_add(s, len, s + j, k - j);
      continue;
    }
    if (memcmp(s + i, "enum ", 5)) continue;
    for (j = i + 5; j < len && !strchr("<(;{\n\xc2", s[j]); j++) { }
    if (j < len && (s[j] == '<' || s[j] == '\xc2')) {
      p6_tn_words(s, len, j + (s[j] == '\xc2' || (j + 1 < len && s[j + 1] == '<') ? 2 : 1));
      continue;
    }
    if (j >= len || s[j] != '(') continue;
    for (depth = 1, j++; j < len && depth > 0; j++) { /* (a => 1, "b", :c<2>, |<d e>) */
      int val = s[j - 1] == '>' || (s[j - 1] == ' ' && s[j - 2] == '>'); /* the value of a pair */
      if (s[j] == '(') depth++;
      else if (s[j] == ')') depth--;
      else if (s[j] == '<') { if (val) { while (j < len && s[j] != '>') j++; } else j = p6_tn_words(s, len, j + 1); }
      else if (s[j] == '"' || s[j] == '\'') {
        for (k = j + 1; k < len && s[k] != s[j]; k++) { }
        if (!val && p6_id_end(s, len, j + 1) == k) p6_tn_add(s, len, s + j + 1, k - j - 1);
        j = k;
      } else if (s[j] == ':') {
        for (j++; j < len && (isdigit((unsigned char)s[j]) || s[j] == '!'); j++) { }
        k = p6_id_end(s, len, j);
        p6_tn_add(s, len, s + j, k - j);
        if (k < len && s[k] == '<') while (k < len && s[k] != '>') k++;
        else k--;
        j = k;
      } else if (p6_idch(s[j])) {
        int e = k = p6_id_end(s, len, j);
        while (e < len && isspace((unsigned char)s[e])) e++;
        if (e + 1 < len && s[e] == '=' && s[e + 1] == '>') p6_tn_add(s, len, s + j, k - j);
        j = k - 1;
      }
    }
  }
}
/* the character in front of the parser is the end of a term: (..)i, 3i */
static int p6_after_close(struct _GREG *G) { char c = G->pos > 0 ? G->buf[G->pos - 1] : 0; return c == ')' || c == ']' || (c >= '0' && c <= '9'); }
/* `i` alone is the imaginary unit unless the program declares a sub, constant or sigilless i */
static int p6_uq_at(struct _GREG *G) { return G->pos + 3 <= G->limit && !memcmp(G->buf + G->pos, p6_uq_cl, 3); }
static int p6_i_decl; /* the program has a sub, constant or enum key i */
static int p6_i_term(void) {
  int k;
  for (k = 0; k < p6_tn_n; k++) if (!strcmp(p6_tn_names[k], "i")) return 0;
  return !p6_sl_name("i") && !p6_i_decl;
}
static int p6_term_name(const char *name) { /* NAME or Enum::NAME */
  if (name[0] == 'i' && !p6_idch(name[1]) && p6_i_term()) return 1;
  int i;
  for (i = 0; name[i]; i++) if (name[i] == ':' && name[i + 1] == ':' && p6_term_name(name + i + 2)) return 1;
  for (i = 0; i < p6_tn_n; i++) {
    size_t l = strlen(p6_tn_names[i]);
    if (!strncmp(name, p6_tn_names[i], l) && !p6_idch(name[l])) return 1;
  }
  return 0;
}
static int p6_sl_name(const char *name) {
  int i;
  for (i = 0; i < p6_sl_n; i++) {
    size_t l = strlen(p6_sl_names[i]);
    if (!strncmp(name, p6_sl_names[i], l) && !(isalnum((unsigned char)name[l]) || name[l] == '_' || name[l] == '-')) return 1;
  }
  return 0;
}

PVIPNode * PVIP_parse_string(pvip_t* pvip, const char *string, int len, int debug, PVIPString **error) {
    PVIPNode *root = NULL;
    p6_sl_scan(string, len);
    p6_tn_scan(string, len);
    p6_i_decl = p6_has_word(string, len, "sub i");
    p6_uops_scan(string, len);
    p6_qq_depth = 0;
    p6_lit_sp = 0;
    p6_furthest = 0;

    GREG g;
    YY_NAME(init)(&g);

#ifdef YY_DEBUG
    g.debug=debug;
#endif

    g.data.line_number = 1;
    g.data.line_number_stack_size = 0;
    g.data.line_number_stack = NULL;
    g.data.is_string   = 1;
    g.data.str = malloc(sizeof(PVIPParserStringState));
    g.data.str->buf     = string;
    g.data.str->len     = len;
    g.data.str->pos     = 0;
    g.data.pvip = pvip;

    if (!YY_NAME(parse)(&g)) {
      if (error) {
        *error = PVIP_string_new();
        PVIP_string_concat(*error, "** Syntax error at line ", strlen("** Syntax error at line "));
        PVIP_string_concat_int(*error, g.data.line_number);
        PVIP_string_concat(*error, "\n", 1);
        if (g.text[0]) {
            PVIP_string_concat(*error, "** near ", strlen("** near "));
            PVIP_string_concat(*error, g.text, strlen(g.text));
        }
        if (g.pos < g.limit || g.data.str->len==g.data.str->pos) {
            g.buf[g.limit]= '\0';
            PVIP_string_concat(*error, " before text \"", strlen(" before text \""));
            while (g.pos < g.limit) {
                if ('\n' == g.buf[g.pos] || '\r' == g.buf[g.pos]) break;
                PVIP_string_concat_char(*error, g.buf[g.pos++]);
            }
            if (g.pos == g.limit) {
                while (g.data.str->len!=g.data.str->pos) {
                    char ch = g.data.str->buf[g.data.str->pos++];
                    if (!ch || '\n' == ch || '\r' == ch) {
                        break;
                    }
                    PVIP_string_concat_char(*error, ch);
                }
            }
            PVIP_string_concat_char(*error, '\"');
        }
        PVIP_string_concat(*error, "\n\n", 2);
        free(g.data.str);
      }
      goto finished;
    }
    if (g.limit!=g.pos) {
        if (error) {
            /* the furthest character the parser looked at */
            int pos = p6_furthest < len ? p6_furthest : len, b, e, line = 1, i;
            while (pos > 0 && isspace((unsigned char)string[pos - 1])) pos--;
            for (i = 0; i < pos; i++) if (string[i] == '\n') line++;
            for (b = pos; b > 0 && string[b - 1] != '\n' && pos - b < 60; b--) ;
            for (e = pos; e < len && string[e] != '\n' && e - pos < 60; e++) ;
            *error = PVIP_string_new();
            PVIP_string_concat(*error, "Syntax error at line ", 21);
            PVIP_string_concat_int(*error, line);
            PVIP_string_concat(*error, " near: ", 7);
            PVIP_string_concat(*error, string + b, pos - b);
            PVIP_string_concat(*error, "<HERE>", 6);
            PVIP_string_concat(*error, string + pos, e - pos);
            PVIP_string_concat_char(*error, '\n');
        }
        goto finished;
    }
    root = g.data.root;

finished:

    free(g.data.line_number_stack);
    free(g.data.str);
    assert(g.data.root);
    YY_NAME(deinit)(&g);
    return root;
}

/*
XXX Output error message to stderr is ugly.
XXX We need to add APIs for getting error message.
 */
PVIPNode * PVIP_parse_fp(pvip_t* pvip, FILE *fp, int debug, PVIPString **error) {
    GREG g;
    YY_NAME(init)(&g);

#ifdef YY_DEBUG
    g.debug=debug;
#endif

    g.data.line_number = 1;
    g.data.line_number_stack_size = 0;
    g.data.line_number_stack = NULL;
    g.data.is_string   = 0;
    g.data.fp = fp;
    g.data.pvip = pvip;

    if (!YY_NAME(parse)(&g)) {
      if (error) {
        *error = PVIP_string_new();
        PVIP_string_concat(*error, "** Syntax error at line ", strlen("** Syntax error at line "));
        PVIP_string_concat_int(*error, g.data.line_number);
        PVIP_string_concat(*error, "\n", 1);
        if (g.text[0]) {
          PVIP_string_concat(*error, "** near ", strlen("** near "));
          PVIP_string_concat(*error, g.text, strlen(g.text));
        }
        if (g.pos < g.limit || !feof(fp)) {
          g.buf[g.limit]= '\0';
          PVIP_string_concat(*error, " before text \"", strlen(" before text \""));
          while (g.pos < g.limit) {
            if ('\n' == g.buf[g.pos] || '\r' == g.buf[g.pos]) break;
            PVIP_string_concat_char(*error, g.buf[g.pos++]);
          }
          if (g.pos == g.limit) {
            int c;
            while (EOF != (c= fgetc(fp)) && '\n' != c && '\r' != c)
            PVIP_string_concat_char(*error, c);
          }
          PVIP_string_concat_char(*error, '\"');
        }
        PVIP_string_concat(*error, "\n\n", 2);
      }
      return NULL;
    }
    if (!feof(fp)) {
      if (error) {
        *error = PVIP_string_new();
        PVIP_string_concat(*error, "Syntax error! At line ", strlen("Syntax error! At line "));
        PVIP_string_concat_int(*error, g.data.line_number);
        PVIP_string_concat(*error, ":\n", strlen(":\n"));
        int i;
        for (i=0; !feof(fp) && i<24; i++) {
          char ch = fgetc(fp);
          if (ch != EOF) {
            PVIP_string_concat_char(*error, ch);
          }
        }
        PVIP_string_concat_char(*error, '\n');
      }
      return NULL;
    }
    free(g.data.line_number_stack);
    free(g.data.str);
    PVIPNode *root = g.data.root;
    assert(g.data.root);
    YY_NAME(deinit)(&g);
    return root;
}

