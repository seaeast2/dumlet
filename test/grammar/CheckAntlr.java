import java.io.BufferedReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Base64;
import org.antlr.v4.runtime.*;

// Optional integration test. No Java code is embedded in the grammar itself.
public final class CheckAntlr {
    private static final BaseErrorListener FAIL = new BaseErrorListener() {
        @Override public void syntaxError(Recognizer<?, ?> r, Object symbol, int line,
                int column, String message, RecognitionException error) {
            throw new AssertionError(line + ":" + column + " " + message);
        }
    };

    public static void main(String[] args) throws Exception {
        int accepted = 0, rejected = 0, count = 0;
        try (BufferedReader input = Files.newBufferedReader(Path.of(args[0]))) {
            String header;
            while ((header = input.readLine()) != null) {
                String[] fields = header.split(" ", 2);
                String verdict = fields[0], path = fields[1];
                try {
                    String source = Files.readString(Path.of(path));
                    dumletLexer lexer = new dumletLexer(CharStreams.fromString(source));
                    lexer.removeErrorListeners();
                    lexer.addErrorListener(FAIL);
                    CommonTokenStream tokens = new CommonTokenStream(lexer);
                    tokens.fill();
                    dumletParser parser = new dumletParser(tokens);
                    parser.removeErrorListeners();
                    if (verdict.equals("accept")) parser.addErrorListener(FAIL);
                    parser.compilationUnit();
                    if (verdict.equals("accept")) {
                        accepted++;
                    } else {
                        if (parser.getNumberOfSyntaxErrors() == 0)
                            throw new AssertionError("unexpected ANTLR acceptance");
                        rejected++;
                        if (verdict.equals("obsolete")) continue;
                    }
                    for (Token t : tokens.getTokens()) {
                        // The C++ lexer consumes the initial BOM before counting columns.
                        if (t.getType() == dumletLexer.BOM && t.getStartIndex() == 0) continue;
                        int column = t.getCharPositionInLine();
                        if (t.getLine() == 1 && source.startsWith("\uFEFF")) column--;
                        String kind = lexer.getVocabulary().getSymbolicName(t.getType());
                        String text = t.getText();
                        if (t.getType() == Token.EOF) {
                            kind = "End";
                            text = "";
                        }
                        // The five implicit literal tokens are contextual identifiers.
                        if (kind == null) kind = "'" + text + "'";
                        String actual = kind + " " + t.getLine() + " " + column + " "
                            + Base64.getEncoder().encodeToString(text.getBytes(StandardCharsets.UTF_8));
                        String expected = input.readLine();
                        if (!actual.equals(expected))
                            throw new AssertionError("expected " + expected + ", got " + actual);
                        count++;
                    }
                } catch (AssertionError e) {
                    throw new AssertionError(path + ": " + e.getMessage(), e);
                }
            }
        }
        if (accepted == 0 || rejected == 0) throw new AssertionError("incomplete corpus");
        System.out.println("ANTLR 4: " + accepted + " accepted, " + rejected
            + " rejected, " + count + " tokens matched");
    }
}
