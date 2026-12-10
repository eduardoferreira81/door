# Rótulos do desktop Door

As máscaras antisserrilhadas usadas pelo perfil experimental são derivadas de
[Inter 4.1, de Rasmus Andersson e colaboradores](https://github.com/rsms/inter/releases/tag/v4.1).
A licença SIL Open Font License 1.1 e os avisos originais estão em [OFL.txt](OFL.txt).
As máscaras derivadas não são distribuídas como arquivos de fonte Inter; servem
como arte gráfica do Door.

O sistema não tem dependência da fonte ou do Pillow em tempo de execução.
Para regenerar o cabeçalho, use o ZIP oficial Inter-4.1.zip; o script confere o
SHA-256. A primeira versão foi produzida com Pillow 13.0.0 / FreeType 2.14.3.

```sh
python3 scripts/make_desktop_labels.py Inter-4.1.zip src/desktop_labels.h
```

As máscaras cobrem apenas os rótulos estáticos de navegação e dos painéis.
Texto dinâmico e escalável ainda não faz parte dessa implementação.
