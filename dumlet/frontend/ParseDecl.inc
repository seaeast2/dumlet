// Included in Parser. Declaration parsing is shared by global and member scopes.
void ParseGlobal();
void ParseClass(bool isInterface);
void ParseEnum();
void ParseMember(GenericClassDecl* owner);
void ParseParameters(GenericFunctionDecl* function);
std::string ParseOperatorName(SourceSpan& symbol);
ModifierOpt ParseModifiers(bool allowLocal);
std::vector<VarDecl*> ParseLocalVariables();
std::vector<VarDecl*> ParseVariables(TypeNode* type, ModifierOpt modifiers, const Token& first);
ExprListNode* ParseArrayInitializer();
ExprNode* ParseClosure();

TypeNode* ParseType();
TypeNode* ParseCreatedName();
ExprListNode* ParseTypeArguments();
std::vector<GenericType*> ParseTypeParameters();
Type* ParseTypeValue();
Type* ParseNamedType();
GenericClassDecl* ClosureBase(const Token& start, Type* result, std::vector<Type*> parameters);
