# Decorador IA (mod de Geode, GD 2.2091, Geode 6.1.0)

## Compilar
**Sin instalar nada:** crea un repositorio en GitHub y sube todo, incluida la carpeta oculta `.github`
(si la web no la sube, usa "Add file > Create new file" y escribe `.github/workflows/build.yml`).
En la pestaña **Actions** espera a que termine y descarga **Build Output**.

**En tu PC (con Geode CLI y SDK):** `geode build` dentro de la carpeta.

Pon el `.geode` en la carpeta `geode/mods` del juego.

## Usar
1. Saca una API key en https://aistudio.google.com/apikey
2. Pégala en los ajustes del mod.
3. En el editor toca **IA** y pide algo ("decóralo estilo cueva"). Haz una copia del nivel antes.

## Otros modelos
Cambia URL y Modelo en ajustes. Si Gemini da error 429 (límite), prueba `gemini-3.5-flash-lite`.
Claude (de pago): `https://api.anthropic.com/v1/chat/completions` con `claude-sonnet-5-6`.

## Límites
- Solo usa decoraciones `d_` y `gdh_`, sin colisión. No edita objetos que ya existen.
- Cambia `tunombre` / `TuNombre` en `mod.json`.
