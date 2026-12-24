@echo off
setlocal
rem Run after building dumlet.sln, from the matching VS Developer Command Prompt.
pushd "%~dp0..\.."
set "cfg=%~1"
if "%cfg%"=="" set "cfg=x64Debug"
set "crt=/MD /O2 /DNDEBUG"
if /i "%cfg:~-5%"=="Debug" set "crt=/MDd /Od /D_DEBUG"
set "obj=dumlet\%cfg%"
if not "%~2"=="" set "obj=%~2\dumlet\%cfg%"
set "tmp=test\tmp\units\%cfg%"
if not exist "%tmp%" mkdir "%tmp%"
set "flags=/nologo /std:c++17 /EHsc /W4 /permissive- %crt%"
set "ir=%obj%\IR.obj %obj%\Verify.obj %obj%\SourceManager.obj"
set opt=%obj%\Inline.obj %obj%\MemorySSA.obj %obj%\ArcOpt.obj %obj%\Escape.obj %obj%\StackObjects.obj %obj%\Unroll.obj
cl %flags% /Fo"%tmp%\ir_tests.obj" /Fe"%tmp%\ir_tests.exe" test\backend\ir_tests.cpp %ir% %obj%\SSA.obj %obj%\Pipeline.obj %obj%\Loops.obj %obj%\Scalar.obj %opt% || exit /b 1
"%tmp%\ir_tests.exe" || exit /b 1
cl %flags% /Fo"%tmp%\machine_tests.obj" /Fe"%tmp%\machine_tests.exe" test\backend\machine_tests.cpp %ir% %obj%\Dvm.obj %obj%\Machine.obj || exit /b 1
"%tmp%\machine_tests.exe" "%tmp%\\" || exit /b 1
rem Reuse the compiler's exact frontend and IR objects, excluding its entry point.
set "front=%obj%\ASTContext.obj %obj%\AstDump.obj %obj%\ASTNode.obj %obj%\ASTPrinter.obj %obj%\ClosureResolver.obj %obj%\Decl.obj %obj%\Diagnostic.obj %obj%\DumletExceptions.obj %obj%\enums.obj %obj%\Expr.obj %obj%\FrontendSession.obj"
set "front=%front% %obj%\Generics.obj %obj%\Lexer.obj %obj%\LocalResolver.obj %obj%\OperatorResolver.obj %obj%\ParseDecl.obj %obj%\ParseExpr.obj %obj%\Parser.obj %obj%\ParseStmt.obj %obj%\ParseType.obj %obj%\Scope.obj %obj%\ScopeStack.obj %obj%\Sema.obj %obj%\SemanticChecker.obj"
set "front=%front% %obj%\Stmt.obj %obj%\Type.obj %obj%\TypeChecker.obj %obj%\TypeEvaluator.obj %obj%\TypeReplacer.obj %obj%\TypeResolver.obj %obj%\utils.obj %obj%\ValueEvaluator.obj %obj%\Visitor.obj"
cl %flags% /I dumlet /Fo"%tmp%\lowering_tests.obj" /Fe"%tmp%\lowering_tests.exe" test\backend\lowering_tests.cpp %ir% %front% %obj%\AstLowerer.obj %obj%\Async.obj || exit /b 1
"%tmp%\lowering_tests.exe" || exit /b 1
popd
