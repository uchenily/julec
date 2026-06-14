grammar Jule;

program
    : topDecl* EOF
    ;

topDecl
    : useDecl
    | structDecl
    | enumDecl
    | traitDecl
    | typeDecl
    | implDecl
    | functionDecl
    ;

useDecl
    : USE STRING_LITERAL terminator?
    ;

functionDecl
    : FN IDENT LPAREN parameterList? RPAREN typeAnnotation? block
    ;

structDecl
    : STRUCT IDENT LBRACE fieldDecl* RBRACE
    ;

fieldDecl
    : IDENT COLON type terminator?
    ;

implDecl
    : IMPL type (FOR type)? LBRACE functionDecl* RBRACE
    ;

enumDecl
    : ENUM IDENT typeAnnotation? LBRACE enumMember* RBRACE
    ;

enumMember
    : IDENT (ASSIGN expression)? COMMA? terminator?
    ;

traitDecl
    : TRAIT IDENT LBRACE traitMember* RBRACE
    ;

traitMember
    : functionSignature
    | type terminator?
    ;

functionSignature
    : ASYNC? FN IDENT LPAREN parameterList? RPAREN typeAnnotation? terminator?
    ;

typeDecl
    : TYPE IDENT (COLON | ASSIGN) type terminator?
    ;

parameterList
    : parameter (COMMA parameter)*
    ;

parameter
    : receiverParameter
    | IDENT COLON type
    ;

receiverParameter
    : MUT? (STAR | AMP) IDENT
    ;

typeAnnotation
    : COLON type
    ;

type
    : IDENT
    ;

block
    : LBRACE statement* RBRACE
    ;

statement
    : variableDecl
    | assignment
    | returnStmt
    | ifStmt
    | matchStmt
    | whileStmt
    | blockStmt
    | exprStmt
    ;

variableDecl
    : (LET | MUT) IDENT (COLON type)? (DECLARE_ASSIGN | ASSIGN) expression terminator?
    ;

assignment
    : IDENT ASSIGN expression terminator?
    ;

returnStmt
    : RETURN expression? terminator?
    ;

ifStmt
    : IF expression block (ELSE (ifStmt | block))?
    ;

matchStmt
    : MATCH expression? LBRACE matchCase* RBRACE
    ;

matchCase
    : BAR expression? COLON statement*
    ;

whileStmt
    : WHILE expression block
    ;

blockStmt
    : block
    ;

exprStmt
    : expression terminator?
    ;

expression
    : logicalOr
    ;

logicalOr
    : logicalAnd (OR_OR logicalAnd)*
    ;

logicalAnd
    : equality (AND_AND equality)*
    ;

equality
    : comparison ((EQUAL | NOT_EQUAL) comparison)*
    ;

comparison
    : additive ((LESS | LESS_EQUAL | GREATER | GREATER_EQUAL) additive)*
    ;

additive
    : multiplicative ((PLUS | MINUS) multiplicative)*
    ;

multiplicative
    : unary ((STAR | SLASH | PERCENT) unary)*
    ;

unary
    : (BANG | MINUS) unary
    | call
    ;

call
    : primary ((LPAREN argumentList? RPAREN) | (LBRACK expression RBRACK))*
    ;

argumentList
    : expression (COMMA expression)*
    ;

primary
    : INT_LITERAL
    | STRING_LITERAL
    | TRUE
    | FALSE
    | arrayLiteral
    | functionLiteral
    | qualifiedName
    | LPAREN expression RPAREN
    ;

functionLiteral
    : FN LPAREN parameterList? RPAREN typeAnnotation? block
    ;

qualifiedName
    : IDENT ((DOT | SCOPE) IDENT)*
    ;

arrayLiteral
    : LBRACK argumentList? RBRACK
    ;

terminator
    : SEMI
    ;

FN: 'fn';
USE: 'use';
STRUCT: 'struct';
IMPL: 'impl';
ENUM: 'enum';
TRAIT: 'trait';
TYPE: 'type';
ASYNC: 'async';
FOR: 'for';
LET: 'let';
MUT: 'mut';
RETURN: 'return';
IF: 'if';
ELSE: 'else';
WHILE: 'while';
MATCH: 'match';
TRUE: 'true';
FALSE: 'false';

DECLARE_ASSIGN: ':=';
SCOPE: '::';
OR_OR: '||';
AND_AND: '&&';
EQUAL: '==';
NOT_EQUAL: '!=';
LESS_EQUAL: '<=';
GREATER_EQUAL: '>=';
ASSIGN: '=';
LESS: '<';
GREATER: '>';
PLUS: '+';
MINUS: '-';
STAR: '*';
SLASH: '/';
PERCENT: '%';
BANG: '!';
BAR: '|';
AMP: '&';
DOT: '.';
COLON: ':';
COMMA: ',';
SEMI: ';';
LPAREN: '(';
RPAREN: ')';
LBRACE: '{';
RBRACE: '}';
LBRACK: '[';
RBRACK: ']';

IDENT
    : [a-zA-Z_][a-zA-Z_0-9]*
    ;

INT_LITERAL
    : [0-9]+
    ;

STRING_LITERAL
    : '"' (ESC | ~["\\\r\n])* '"'
    ;

fragment ESC
    : '\\' ["\\/bfnrt]
    ;

LINE_COMMENT
    : '//' ~[\r\n]* -> skip
    ;

BLOCK_COMMENT
    : '/*' .*? '*/' -> skip
    ;

WS
    : [ \t\r\n]+ -> skip
    ;
