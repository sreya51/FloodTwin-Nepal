#include <GL/freeglut.h>
#include <iostream>
#include <fstream>
#include <vector>
#include <cmath>
#include <cstdlib>

using namespace std;

const int W = 1200;
const int H = 800;

vector<unsigned char> originalImage;
vector<unsigned char> animatedImage;

float timeValue = 0.0f;

int winW = W;
int winH = H;

// --------------------------------
// HELPER
// --------------------------------
int clampInt(int v, int low, int high)
{
    if (v < low) return low;
    if (v > high) return high;
    return v;
}

unsigned char clampColor(int v)
{
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (unsigned char)v;
}

// --------------------------------
// BMP LOADER
// --------------------------------
unsigned int readInt(unsigned char* p)
{
    return p[0] |
          (p[1] << 8) |
          (p[2] << 16) |
          (p[3] << 24);
}

bool loadBMP(const char* filename)
{
    ifstream file(filename, ios::binary);

    if (!file.is_open())
    {
        cout << "Cannot find valley.bmp!" << endl;
        return false;
    }

    unsigned char header[54];
    file.read((char*)header, 54);

    if (!file || header[0] != 'B' || header[1] != 'M')
    {
        cout << "Not a valid BMP file!" << endl;
        return false;
    }

    int width  = readInt(&header[18]);
    int height = readInt(&header[22]);
    int offset = readInt(&header[10]);

    int bits = header[28] | (header[29] << 8);

    if (width != W || abs(height) != H || bits != 24 || readInt(&header[30]) != 0)
    {
        cout << "Invalid BMP format! Need 1200x800, 24-bit BMP." << endl;
        return false;
    }

    int rowSize = (W * 3 + 3) & (~3);
    vector<unsigned char> row(rowSize);

    originalImage.resize(W * H * 3);
    animatedImage.resize(W * H * 3);

    file.seekg(offset, ios::beg);

    for (int y = 0; y < H; y++)
    {
        file.read((char*)row.data(), rowSize);

        if (!file) return false;

        int destY;
        if (height > 0)
            destY = y;              // bottom-up BMP
        else
            destY = H - 1 - y;      // top-down BMP

        for (int x = 0; x < W; x++)
        {
            int src = x * 3;
            int dst = (destY * W + x) * 3;

            originalImage[dst + 0] = row[src + 2]; // R
            originalImage[dst + 1] = row[src + 1]; // G
            originalImage[dst + 2] = row[src + 0]; // B
        }
    }

    file.close();

    cout << "Valley image loaded successfully!" << endl;
    return true;
}

// --------------------------------
// PIXEL ACCESS
// --------------------------------
void getRGB(const vector<unsigned char>& img, int x, int y, int& r, int& g, int& b)
{
    if (x < 0 || x >= W || y < 0 || y >= H)
    {
        r = g = b = 0;
        return;
    }

    int idx = (y * W + x) * 3;
    r = img[idx + 0];
    g = img[idx + 1];
    b = img[idx + 2];
}

void setRGB(vector<unsigned char>& img, int x, int y, int r, int g, int b)
{
    if (x < 0 || x >= W || y < 0 || y >= H) return;

    int idx = (y * W + x) * 3;
    img[idx + 0] = clampColor(r);
    img[idx + 1] = clampColor(g);
    img[idx + 2] = clampColor(b);
}

// --------------------------------
// REGION DETECTION
// IMPORTANT: y in image buffer starts from bottom.
// topY = distance from TOP of image
// --------------------------------
int topCoord(int y)
{
    return H - 1 - y;
}

// SKY DETECTION
bool isSky(int x, int y)
{
    int topY = topCoord(y);

    if (topY > 230) return false; // only upper area

    int r, g, b;
    getRGB(originalImage, x, y, r, g, b);

    return (b > r + 20 && b > g + 8 && b > 100);
}

// CLOUD DETECTION
bool isCloud(int x, int y)
{
    int topY = topCoord(y);

    if (topY > 260) return false;

    int r, g, b;
    getRGB(originalImage, x, y, r, g, b);

    return (r > 210 && g > 210 && b > 210);
}

// WATER / FLOOD DETECTION
bool isWater(int x, int y)
{
    int topY = topCoord(y);

    // flood water mostly middle to lower part
    if (topY < 180) return false;

    int r, g, b;
    getRGB(originalImage, x, y, r, g, b);

    // muddy brown flood water
    bool muddyWater =
        (r > 85 && g > 60 && b > 35 &&
         r > g && g > b &&
         (r - b) < 150);

    // white foam
    bool whiteFoam =
        (r > 165 && g > 155 && b > 140 &&
         abs(r - g) < 45 &&
         abs(g - b) < 45);

    return muddyWater || whiteFoam;
}

// --------------------------------
// FIND NEAREST WATER SOURCE
// --------------------------------
bool findNearbyWater(int sx, int sy, int& outX, int& outY)
{
    for (int radius = 0; radius <= 5; radius++)
    {
        for (int dy = -radius; dy <= radius; dy++)
        {
            for (int dx = -radius; dx <= radius; dx++)
            {
                int nx = sx + dx;
                int ny = sy + dy;

                if (nx >= 0 && nx < W && ny >= 0 && ny < H)
                {
                    if (isWater(nx, ny))
                    {
                        outX = nx;
                        outY = ny;
                        return true;
                    }
                }
            }
        }
    }

    return false;
}

// --------------------------------
// ANIMATION
// --------------------------------
void updateImage()
{
    animatedImage = originalImage;

    // ---------- 1. Move clouds ----------
    for (int y = 0; y < H; y++)
    {
        for (int x = 0; x < W; x++)
        {
            if (!isCloud(x, y)) continue;

            float drift = timeValue * 10.0f;   // cloud speed
            int sx = x - (int)drift;

            while (sx < 0) sx += W;

            if (isCloud(sx, y))
            {
                int r, g, b;
                getRGB(originalImage, sx, y, r, g, b);
                setRGB(animatedImage, x, y, r, g, b);
            }
        }
    }

    // ---------- 2. Slight sky shimmer ----------
    for (int y = 0; y < H; y++)
    {
        for (int x = 0; x < W; x++)
        {
            if (!isSky(x, y) || isCloud(x, y)) continue;

            int r, g, b;
            getRGB(animatedImage, x, y, r, g, b);

            float glow = 5.0f * sin(timeValue * 0.8f + x * 0.01f);
            setRGB(animatedImage, x, y,
                   r + (int)(glow * 0.2f),
                   g + (int)(glow * 0.2f),
                   b + (int)(glow * 0.5f));
        }
    }

    // ---------- 3. Animate flood water ----------
    for (int y = 0; y < H; y++)
    {
        for (int x = 0; x < W; x++)
        {
            if (!isWater(x, y)) continue;

            float wave1 = 8.0f * sin(0.020f * y + timeValue * 4.0f);
            float wave2 = 5.0f * sin(0.018f * x + timeValue * 5.5f);
            float wave3 = 3.0f * sin(0.040f * (x + y) + timeValue * 6.0f);

            int sx = x + (int)(wave1 + wave2);
            int sy = y + (int)(wave3);

            sx = clampInt(sx, 0, W - 1);
            sy = clampInt(sy, 0, H - 1);

            int srcX = sx;
            int srcY = sy;

            if (!isWater(srcX, srcY))
            {
                if (!findNearbyWater(sx, sy, srcX, srcY))
                {
                    srcX = x;
                    srcY = y;
                }
            }

            int r, g, b;
            getRGB(originalImage, srcX, srcY, r, g, b);

            // shimmer / brightness variation
            float shimmer = 1.0f + 0.10f * sin(timeValue * 8.0f + x * 0.05f + y * 0.04f);

            int nr = (int)(r * shimmer);
            int ng = (int)(g * shimmer);
            int nb = (int)(b * shimmer);

            // extra foam sparkle
            if (r > 160 && g > 150 && b > 135)
            {
                float sparkle = 20.0f * (0.5f + 0.5f * sin(timeValue * 10.0f + x * 0.07f));
                nr += (int)sparkle;
                ng += (int)sparkle;
                nb += (int)sparkle;
            }

            setRGB(animatedImage, x, y, nr, ng, nb);
        }
    }
}

// --------------------------------
// DISPLAY
// --------------------------------
void display()
{
    glClear(GL_COLOR_BUFFER_BIT);

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    glRasterPos2i(0, 0);

    glPixelZoom((float)winW / W, (float)winH / H);

    glDrawPixels(W, H, GL_RGB, GL_UNSIGNED_BYTE, animatedImage.data());

    glPixelZoom(1.0f, 1.0f);

    glutSwapBuffers();
}

// --------------------------------
// TIMER
// --------------------------------
void timer(int value)
{
    timeValue += 0.05f;

    updateImage();

    glutPostRedisplay();
    glutTimerFunc(30, timer, 0);
}

// --------------------------------
// RESHAPE
// --------------------------------
void reshape(int width, int height)
{
    winW = width;
    winH = height;

    glViewport(0, 0, width, height);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluOrtho2D(0, W, 0, H);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

// --------------------------------
// MAIN
// --------------------------------
int main(int argc, char** argv)
{
    glutInit(&argc, argv);
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGB);

    const char* imagePath1 = "valley.bmp";
    const char* imagePath2 = "C:\\Users\\mahbu\\Documents\\GLUT_Starter\\bin\\Debug\\valley.bmp";

    bool loaded = loadBMP(imagePath1);

    if (!loaded)
        loaded = loadBMP(imagePath2);

    if (!loaded)
    {
        cout << "Please put valley.bmp inside bin\\Debug folder." << endl;
        system("pause");
        return 1;
    }

    updateImage();

    glutInitWindowSize(W, H);
    glutInitWindowPosition(100, 50);
    glutCreateWindow("FloodTwin Nepal - Realistic Animated Flood");

    glClearColor(0, 0, 0, 1);

    glutDisplayFunc(display);
    glutReshapeFunc(reshape);
    glutTimerFunc(30, timer, 0);

    glutMainLoop();
    return 0;
}
